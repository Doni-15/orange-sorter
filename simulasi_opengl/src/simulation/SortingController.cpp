#include "simulation/SortingController.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sim {

const char* SortingController::stateName(SimState s) {
    switch (s) {
        case SimState::IDLE:              return "IDLE";
        case SimState::FRUIT_LOADING:     return "FRUIT_LOADING";
        case SimState::FRUIT_DETECTED:    return "FRUIT_DETECTED";
        case SimState::FRUIT_STABILIZING: return "FRUIT_STABILIZING";
        case SimState::COLOR_SAMPLING:    return "COLOR_SAMPLING";
        case SimState::SIZE_MEASUREMENT:  return "SIZE_MEASUREMENT";
        case SimState::CLASSIFICATION:    return "CLASSIFICATION";
        case SimState::GUIDE_POSITIONING: return "GUIDE_POSITIONING";
        case SimState::GUIDE_SETTLING:    return "GUIDE_SETTLING";
        case SimState::GATE_OPENING:      return "GATE_OPENING";
        case SimState::FRUIT_RELEASE:     return "FRUIT_RELEASE";
        case SimState::FRUIT_TRANSIT:     return "FRUIT_TRANSIT";
        case SimState::FRUIT_ARRIVAL:     return "FRUIT_ARRIVAL";
        case SimState::GATE_CLOSING:      return "GATE_CLOSING";
        case SimState::RESET:             return "RESET";
        case SimState::ERROR:             return "ERROR";
    }
    return "UNKNOWN";
}

const char* SortingController::categoryName(int cat) {
    if (cat == 0) return "Mentah";
    if (cat == 1) return "Set. Matang";
    if (cat == 2) return "Matang";
    return "Unclassified";
}

const char* SortingController::binName(int binIdx) {
    if (binIdx == 0) return "W1 (Mentah)";
    if (binIdx == 1) return "W2 (Set.Mat)";
    if (binIdx == 2) return "W3 (Matang)";
    return "None";
}

void SortingController::init(const AppConfig& cfg, Kinematics* kin, PhysicsWorld* phys, Logger* log) {
    g_ = cfg.geom;
    sc_ = cfg.sim;
    kin_ = kin;
    phys_ = phys;
    log_ = log;
    sensors_.init(cfg);
    reseedRng(spawnCfg.randomSeed);
    resetAll();
}

void SortingController::reseedRng(uint32_t seed) {
    spawnCfg.randomSeed = seed;
    rng_.seed(seed);
}

void SortingController::clearQueue() {
    queue_.clear();
    queueFullWarning_ = false;
}

void SortingController::resetAll() {
    state_ = SimState::IDLE;
    stateTimer_ = 0.0f;
    physicsAccum_ = 0.0f;
    cycleCatCursor_ = 0;
    queue_.clear();
    queueFullWarning_ = false;
    activeFruit_ = FruitBody{};
    activeSummary_ = FruitRecordSummary{};
    lastFinishedSummary_ = FruitRecordSummary{};
    settledFruits_.clear();
    stats_ = SortingStats{};
    sensors_.reset();
    reseedRng(spawnCfg.randomSeed);
    if (kin_) kin_->setImmediate(g_.s1AngClosed, g_.s2AngW2);
    if (log_) log_->log(LogLevel::Info, simTime_, "Simulation reset to IDLE (FIFO Queue cleared, S1=0°, S2=0°).");
}

void SortingController::transitionTo(SimState next, const std::string& reason) {
    state_ = next;
    stateTimer_ = 0.0f;
    binSettleTimer_ = 0.0f;
    if (log_ && !reason.empty()) {
        log_->log(LogLevel::Event, simTime_, std::string("[") + stateName(next) + "] " + reason);
    }
}

float SortingController::targetS2AngleForClass(int cls) const {
    if (cls == 0) return g_.s2AngW1;
    if (cls == 2) return g_.s2AngW3;
    return g_.s2AngW2;
}

int SortingController::resolveMaturity(MaturityMode mm) {
    switch (mm) {
        case MaturityMode::Mentah:         return 0;
        case MaturityMode::SetengahMatang: return 1;
        case MaturityMode::Matang:         return 2;
        case MaturityMode::Random: {
            std::uniform_int_distribution<int> d(0, 2);
            return d(rng_);
        }
        case MaturityMode::Cycle: {
            int c = cycleCatCursor_;
            cycleCatCursor_ = (cycleCatCursor_ + 1) % 3;
            return c;
        }
    }
    return 0;
}

void SortingController::resolveSizeAndMass(SizeMode sm, float& outDiamMm, float& outMassG) {
    // STRICTLY INDEPENDENT of Maturity! Mass scales physically with volume (~D^3) inside [80..300 g]
    auto massFromDiam = [](float dMm) {
        float t = std::clamp((dMm - 50.0f) / 40.0f, 0.0f, 1.0f);
        return 85.0f + t * 210.0f;
    };
    switch (sm) {
        case SizeMode::Kecil:  outDiamMm = 55.0f; outMassG = massFromDiam(55.0f); break;
        case SizeMode::Sedang: outDiamMm = 70.0f; outMassG = massFromDiam(70.0f); break;
        case SizeMode::Besar:  outDiamMm = 85.0f; outMassG = massFromDiam(85.0f); break;
        case SizeMode::Custom: outDiamMm = spawnCfg.customDiameterMm; outMassG = spawnCfg.customMassG; break;
        case SizeMode::Random: {
            std::uniform_real_distribution<float> d(52.0f, 88.0f);
            outDiamMm = std::round(d(rng_));
            outMassG  = massFromDiam(outDiamMm);
            break;
        }
    }
}

bool SortingController::enqueueExactFruit(const QueuedFruit& qf) {
    if (queue_.size() >= kMaxQueueCapacity) {
        queueFullWarning_ = true;
        if (log_) log_->log(LogLevel::Warn, simTime_, "FIFO QUEUE FULL (60/60) - wait for current oranges to clear!");
        return false;
    }
    queueFullWarning_ = false;
    queue_.push_back(qf);
    // If idle right now, immediately dispatch head of FIFO queue!
    if (state_ == SimState::IDLE) {
        QueuedFruit next = queue_.front();
        queue_.pop_front();
        startQueuedFruit(next);
    }
    return true;
}

bool SortingController::enqueueConfiguredFruit() {
    QueuedFruit qf;
    qf.category = resolveMaturity(spawnCfg.maturityMode);
    resolveSizeAndMass(spawnCfg.sizeMode, qf.diameterMm, qf.massG);
    qf.oblate = spawnCfg.oblate;
    qf.lateralOffsetMm = spawnCfg.lateralOffsetMm;
    return enqueueExactFruit(qf);
}

bool SortingController::enqueueCategoryWithCurrentSize(int explicitCategory) {
    QueuedFruit qf;
    qf.category = std::clamp(explicitCategory, 0, 2);
    // Uses user's INDEPENDENT SizeMode — NEVER forces Mentah=Kecil or Matang=Besar!
    resolveSizeAndMass(spawnCfg.sizeMode, qf.diameterMm, qf.massG);
    qf.oblate = spawnCfg.oblate;
    qf.lateralOffsetMm = spawnCfg.lateralOffsetMm;
    return enqueueExactFruit(qf);
}

int SortingController::enqueue3Mix() {
    int added = 0;
    for (int cat = 0; cat < 3; ++cat) {
        if (enqueueCategoryWithCurrentSize(cat)) added++;
    }
    return added;
}

int SortingController::enqueue9FullCombinations() {
    // Exact 9 independent combinations: {Mentah, Set.Matang, Matang} x {Kecil 55, Sedang 70, Besar 85}
    const float sizes[3] = {55.0f, 70.0f, 85.0f};
    const float masses[3] = {110.0f, 180.0f, 265.0f};
    int added = 0;
    for (int cat = 0; cat < 3; ++cat) {
        for (int sz = 0; sz < 3; ++sz) {
            QueuedFruit qf;
            qf.category = cat;
            qf.diameterMm = sizes[sz];
            qf.massG = masses[sz];
            qf.oblate = spawnCfg.oblate;
            qf.lateralOffsetMm = spawnCfg.lateralOffsetMm;
            if (enqueueExactFruit(qf)) added++;
        }
    }
    if (log_) log_->log(LogLevel::Info, simTime_, "Enqueued 9 Full Combinations (3 Maturities x 3 Sizes [55/70/85 mm]).");
    return added;
}

int SortingController::enqueueBalancedMix(int perClassCount) {
    // Generate balanced perClassCount per maturity with INDEPENDENT random sizes (reproducible via rng_ seed!)
    std::vector<QueuedFruit> batch;
    batch.reserve(static_cast<size_t>(perClassCount) * 3);
    const float sizePool[3] = {55.0f, 70.0f, 85.0f};
    std::uniform_real_distribution<float> jitter(-3.0f, 3.0f);
    for (int cat = 0; cat < 3; ++cat) {
        for (int k = 0; k < perClassCount; ++k) {
            QueuedFruit qf;
            qf.category = cat;
            float baseD = sizePool[k % 3]; // balanced Kecil/Sedang/Besar inside EVERY maturity class!
            qf.diameterMm = std::clamp(std::round(baseD + jitter(rng_)), 50.0f, 90.0f);
            qf.massG = 85.0f + ((qf.diameterMm - 50.0f) / 40.0f) * 210.0f;
            qf.oblate = spawnCfg.oblate;
            qf.lateralOffsetMm = spawnCfg.lateralOffsetMm;
            batch.push_back(qf);
        }
    }
    std::shuffle(batch.begin(), batch.end(), rng_);
    int added = 0;
    for (const auto& qf : batch) {
        if (enqueueExactFruit(qf)) added++;
    }
    if (log_) log_->log(LogLevel::Info, simTime_,
        "Enqueued Balanced Mix (" + std::to_string(added) + " fruits: " + std::to_string(perClassCount) + "/class, seed=" + std::to_string(spawnCfg.randomSeed) + ").");
    return added;
}

void SortingController::startQueuedFruit(const QueuedFruit& qf) {
    FruitBody f;
    f.fruitId = nextFruitId_++;
    f.trueCategory = std::clamp(qf.category, 0, 2);
    f.diameterMm = failures.fruitStuckInTunnel ? (g_.pvcID + 1.5f) : qf.diameterMm;
    f.massG = qf.massG;
    f.oblate = qf.oblate;

    if (kin_) {
        kin_->commandS1(g_.s1AngClosed, false);
        kin_->commandS2(g_.s2AngW2, false);
    }
    phys_->spawnFruit(f, qf.lateralOffsetMm);
    activeFruit_ = f;
    activeSummary_ = FruitRecordSummary{};
    activeSummary_.fruitId = f.fruitId;
    activeSummary_.trueCategory = f.trueCategory;
    activeSummary_.diameterMm = f.diameterMm;
    activeSummary_.sizeCategory = (f.diameterMm < g_.sizeSmallMaxCm*10.0f) ? "Kecil"
                                : (f.diameterMm <= g_.sizeMedMaxCm*10.0f ? "Sedang" : "Besar");
    demoParam_ = 0.0f;
    sensors_.reset();

    char buf[160];
    std::snprintf(buf, sizeof(buf), "Loaded #%d: %s | Ø%.0f mm (%s, %.0f g, oblate=%.2f)",
                  f.fruitId, categoryName(f.trueCategory), f.diameterMm,
                  activeSummary_.sizeCategory.c_str(), f.massG, f.oblate);
    transitionTo(SimState::FRUIT_LOADING, buf);
}

void SortingController::update(float frameDt) {
    if (!playing) return;
    float clampedFrame = std::min(frameDt, 0.05f);
    physicsAccum_ += clampedFrame * playbackSpeed;
    const int maxSteps = 24;
    int steps = 0;
    while (physicsAccum_ >= sc_.fixedDt && steps < maxSteps) {
        tickFixed(sc_.fixedDt);
        physicsAccum_ -= sc_.fixedDt;
        steps++;
    }
}

void SortingController::stepOnceFixed() {
    tickFixed(sc_.fixedDt);
}

std::string SortingController::simulatedTimestampStr() const {
    int totalSec = static_cast<int>(simTime_);
    if (failures.wifiDisconnected) {
        char b[32];
        std::snprintf(b, sizeof(b), "T+%05ds [OFFLINE]", totalSec);
        return b;
    }
    int hh = (14 + totalSec / 3600) % 24;
    int mm = (20 + (totalSec / 60) % 60) % 60;
    int ss = totalSec % 60;
    char b[32];
    std::snprintf(b, sizeof(b), "%02d:%02d:%02d WIB [SIM]", hh, mm, ss);
    return b;
}

void SortingController::finalizeFruit(FruitOutcome outcome, bool isTimeout, bool isUnclassified) {
    activeFruit_.outcome = outcome;
    activeSummary_.outcome = outcome;
    stats_.totalFruits++;

    int trueC = std::clamp(activeSummary_.trueCategory, 0, 2);
    int predC = activeSummary_.predictedCategory;
    int cmdB  = activeSummary_.commandedBin;

    // 1. Classification Matrix (never drops unclassified fruits from totalFruits!)
    if (isUnclassified || predC < 0 || predC > 2) {
        stats_.unclassifiedCount++;
    } else {
        stats_.classifiedCount++;
        stats_.classCM[trueC][predC]++;
        if (predC == trueC) stats_.classCorrect++;
    }

    // 2. Physical landing outcome
    int landedBin = -1;
    if (outcome == FruitOutcome::LandedW1) { landedBin = 0; stats_.countW1++; }
    else if (outcome == FruitOutcome::LandedW2) { landedBin = 1; stats_.countW2++; }
    else if (outcome == FruitOutcome::LandedW3) { landedBin = 2; stats_.countW3++; }
    activeSummary_.actualLandedBin = landedBin;

    // 3. Mechanical Routing Matrix (commandedBin vs actualLandedBin)
    if (cmdB >= 0 && cmdB <= 2) {
        stats_.mechAttempted++;
        if (landedBin >= 0 && landedBin <= 2) {
            stats_.mechCM[cmdB][landedBin]++;
            if (landedBin == cmdB) stats_.mechCorrect++;
        }
    }

    // 4. End-to-End Honest Accounting
    if (isUnclassified) {
        if (log_) log_->log(LogLevel::Error, simTime_, "UNCLASSIFIED: Orange #" + std::to_string(activeFruit_.fruitId) + " held safely at closed gate.");
    } else if (outcome == FruitOutcome::Jammed) {
        stats_.jammedCount++;
        if (isTimeout) stats_.timeoutCount++;
        if (log_) {
            glm::vec3 pm = activeFruit_.posMm();
            char buf[160];
            std::snprintf(buf, sizeof(buf), "FAULT: Orange #%d JAMMED at (X=%.1f, Y=%.1f, Z=%.1f mm, v=%.2f m/s)!",
                          activeFruit_.fruitId, pm.x, pm.y, pm.z, glm::length(activeFruit_.velM));
            log_->log(LogLevel::Error, simTime_, buf);
        }
    } else if (outcome == FruitOutcome::DroppedOutside) {
        stats_.droppedOutsideCount++;
        if (log_) {
            glm::vec3 pm = activeFruit_.posMm();
            char buf[160];
            std::snprintf(buf, sizeof(buf), "FAULT: Orange #%d DROPPED OUTSIDE at (X=%.1f, Y=%.1f, Z=%.1f mm, v=%.2f m/s)!",
                          activeFruit_.fruitId, pm.x, pm.y, pm.z, glm::length(activeFruit_.velM));
            log_->log(LogLevel::Error, simTime_, buf);
        }
    } else if (landedBin >= 0) {
        if (landedBin == trueC) {
            stats_.endToEndCorrect++;
            if (log_) log_->log(LogLevel::Info, simTime_,
                "SORTED OK: #" + std::to_string(activeFruit_.fruitId) + " " + categoryName(trueC) +
                " (" + activeSummary_.sizeCategory + ") -> " + binName(landedBin));
        } else {
            stats_.wrongBinCount++;
            if (log_) log_->log(LogLevel::Warn, simTime_,
                "WRONG BIN: #" + std::to_string(activeFruit_.fruitId) + " " + categoryName(trueC) +
                " landed in " + binName(landedBin) + " (expected " + binName(trueC) + ")!");
        }
    }

    lastFinishedSummary_ = activeSummary_;

    // Keep last 18 settled fruits visibly seated inside the hollow bins!
    if (landedBin >= 0) {
        if (settledFruits_.size() >= 18) settledFruits_.erase(settledFruits_.begin());
        settledFruits_.push_back(activeFruit_);
    }
    activeFruit_.active = false;
}

void SortingController::updateDemonstrationTrajectory(float dt) {
    if (!activeFruit_.active) return;
    float r = activeFruit_.diameterMm * 0.5f;
    float sGateStop = g_.ramp.sFromY(g_.s1YGate + g_.tAcr*0.5f + g_.s1PinProj) + r + 1.0f;
    if (state_ == SimState::FRUIT_LOADING) {
        demoParam_ = std::min(1.0f, demoParam_ + dt * 1.4f);
        float sRear = g_.ramp.sFromY(g_.pvcYRear) - 22.0f;
        float s = sRear + demoParam_ * (sGateStop - sRear);
        activeFruit_.posM = mmToM(g_.ramp.toWorld(g_.xCenter, s, g_.pvcWall + r));
    } else if (state_ == SimState::FRUIT_TRANSIT || state_ == SimState::FRUIT_RELEASE) {
        demoParam_ = std::min(1.0f, demoParam_ + dt * 1.15f);
        int cls = std::clamp(activeSummary_.commandedBin >= 0 ? activeSummary_.commandedBin : 1, 0, 2);
        float targetX = 0.5f * (g_.bins[cls].xMin + g_.bins[cls].xMax);
        float s = sGateStop * (1.0f - demoParam_);
        float x = g_.xCenter + (targetX - g_.xCenter) * std::pow(demoParam_, 1.5f);
        glm::vec3 p = g_.ramp.toWorld(x, s, r);
        if (demoParam_ > 0.85f) {
            float dropT = (demoParam_ - 0.85f) / 0.15f;
            p.y = g_.ramp.yLip - dropT * 25.0f;
            p.z = g_.ramp.zLip * (1.0f - dropT) + (g_.binWall + r) * dropT;
        }
        activeFruit_.posM = mmToM(p);
    }
}

void SortingController::tickFixed(float dt) {
    simTime_ += dt;
    stateTimer_ += dt;

    kin_->s1.stalledFault    = failures.servoS1Stalled || failures.fruitStuckAtGate;
    kin_->s2.stalledFault    = failures.servoS2Stalled;
    kin_->s2.angularErrorDeg = failures.servoS2AngularError ? failures.s2ErrorDeg : 0.0f;
    kin_->update(dt);

    if (mode == SimMode::Physics) {
        phys_->step(dt, activeFruit_, *kin_, settledFruits_,
                    failures.frictionMultiplier, failures.restitutionMultiplier);
    } else {
        updateDemonstrationTrajectory(dt);
    }

    switch (state_) {
        case SimState::IDLE:
            if (!queue_.empty()) {
                QueuedFruit next = queue_.front();
                queue_.pop_front();
                queueFullWarning_ = false;
                startQueuedFruit(next);
            }
            break;

        case SimState::FRUIT_LOADING: {
            glm::vec3 p = activeFruit_.posMm();
            bool reachedSensor = (p.y <= g_.ySensPlane + 28.0f && p.y >= g_.s1YGate - 10.0f);
            if (mode == SimMode::Demonstration && demoParam_ >= 0.99f) reachedSensor = true;
            if (reachedSensor) {
                transitionTo(SimState::FRUIT_DETECTED, "EC-01 HC-SR04 detected fruit centered on rounded stopper pins.");
            } else if (stateTimer_ > sc_.jamTimeout + 1.5f) {
                finalizeFruit(FruitOutcome::Jammed, true, false);
                transitionTo(SimState::ERROR, "Fruit failed to reach gate (stuck in PVC bore!).");
            }
            break;
        }

        case SimState::FRUIT_DETECTED:
            if (stateTimer_ >= 0.12f) {
                transitionTo(SimState::FRUIT_STABILIZING, "Fruit gently seating in S-P09B rounded dual-pin cradle.");
            }
            break;

        case SimState::FRUIT_STABILIZING: {
            float spd = (mode == SimMode::Physics) ? glm::length(activeFruit_.velM) : 0.0f;
            if ((stateTimer_ >= sc_.stabilizeS && spd < 0.08f) || stateTimer_ >= 1.2f) {
                transitionTo(SimState::COLOR_SAMPLING, "TCS34725 sampling 10x RGB inside matte-black tunnel.");
            }
            break;
        }

        case SimState::COLOR_SAMPLING:
            sensors_.sampleColor(activeFruit_, stateTimer_ / sc_.colorSampleS, failures.sensorReadFailure);
            if (failures.gateOpensTooEarly && stateTimer_ > 0.12f) {
                activeSummary_.commandedBin = 1; // S2 still at neutral W2
                kin_->commandS1(g_.s1AngOpen, false);
                transitionTo(SimState::FRUIT_TRANSIT, "FAULT INJECTED: Gate opened prematurely during sampling!");
                break;
            }
            if (stateTimer_ >= sc_.colorSampleS) {
                transitionTo(SimState::SIZE_MEASUREMENT, "EC-01 Elevated Side HC-SR04 measuring distance (alpha=35°, d0=165).");
            }
            break;

        case SimState::SIZE_MEASUREMENT:
            sensors_.sampleSize(activeFruit_, stateTimer_ / sc_.sizeMeasureS, failures.sensorReadFailure);
            if (stateTimer_ >= sc_.sizeMeasureS) {
                activeSummary_.sizeCategory = sensors_.reading().sizeCategory;
                transitionTo(SimState::CLASSIFICATION, "Running Color x Size classification & inverse diameter rule.");
            }
            break;

        case SimState::CLASSIFICATION:
            sensors_.runClassification(failures.sensorReadFailure);
            activeSummary_.predictedCategory = sensors_.reading().predictedClass;
            if (sensors_.reading().predictedClass < 0) {
                finalizeFruit(FruitOutcome::Jammed, false, true);
                transitionTo(SimState::ERROR, "Sensor read failure - gate held CLOSED (unclassified).");
            } else {
                activeSummary_.commandedBin = sensors_.reading().predictedClass;
                float tgt = targetS2AngleForClass(activeSummary_.commandedBin);
                kin_->commandS2(tgt, false);
                transitionTo(SimState::GUIDE_POSITIONING,
                    "Classified " + sensors_.reading().maturityCategory + " | Grade " +
                    sensors_.reading().businessSubGrade + " -> Slewing empty S2 guide to " + std::to_string((int)tgt) + "°.");
            }
            break;

        case SimState::GUIDE_POSITIONING:
            if (failures.guideNotReady && stateTimer_ > 0.06f) {
                kin_->commandS1(g_.s1AngOpen, false);
                transitionTo(SimState::GATE_OPENING, "FAULT INJECTED: Opening S1 before S2 reached target!");
                break;
            }
            if (kin_->s2.atTarget(1.5f) || stateTimer_ > 1.2f) {
                transitionTo(SimState::GUIDE_SETTLING, "S2 guide locked; settling before opening S1 gate + stopper.");
            }
            break;

        case SimState::GUIDE_SETTLING:
            if (stateTimer_ >= sc_.guideSettleS) {
                kin_->commandS1(g_.s1AngOpen, false);
                transitionTo(SimState::GATE_OPENING, "Commanding S1 SG90 -> +90° (Blade + Rounded Stopper retract OUTWARD!).");
            }
            break;

        case SimState::GATE_OPENING:
            if (kin_->s1.currentDeg >= 82.0f) {
                demoParam_ = 0.0f;
                activeFruit_.releasedFromGate = true;
                transitionTo(SimState::FRUIT_RELEASE, "S1 gate & stopper pins clear (+90°); releasing fruit.");
            } else if (stateTimer_ > 1.5f) {
                finalizeFruit(FruitOutcome::Jammed, true, false);
                transitionTo(SimState::ERROR, "Servo S1 failed to open (stalled / stuck at gate!).");
            }
            break;

        case SimState::FRUIT_RELEASE:
            if (stateTimer_ >= 0.08f) {
                transitionTo(SimState::FRUIT_TRANSIT, "Fruit rolling through S2 guide chute under gravity.");
            }
            break;

        case SimState::FRUIT_TRANSIT: {
            if (failures.gateClosesTooEarly && stateTimer_ > 0.14f) {
                kin_->commandS1(g_.s1AngClosed, false);
            }
            if (mode == SimMode::Demonstration) {
                if (demoParam_ >= 0.99f) {
                    int cls = std::clamp(activeSummary_.commandedBin >= 0 ? activeSummary_.commandedBin : 1, 0, 2);
                    FruitOutcome fo = (cls==0) ? FruitOutcome::LandedW1 : (cls==1 ? FruitOutcome::LandedW2 : FruitOutcome::LandedW3);
                    finalizeFruit(fo);
                    transitionTo(SimState::FRUIT_ARRIVAL, "Demo fruit arrived in target bin.");
                }
            } else {
                FruitOutcome out = phys_->evaluateBinOutcome(activeFruit_);
                float spd = glm::length(activeFruit_.velM);
                if (out == FruitOutcome::DroppedOutside) {
                    finalizeFruit(out);
                    transitionTo(SimState::ERROR, "Fruit escaped outside catch bins!");
                } else if (out != FruitOutcome::InTransit) {
                    // Physically wait inside the bin so fruit falls to bin floor / nests stably before locking!
                    binSettleTimer_ += dt;
                    if ((binSettleTimer_ >= 0.30f && spd < 0.16f) || binSettleTimer_ >= 0.90f) {
                        finalizeFruit(out);
                        transitionTo(SimState::FRUIT_ARRIVAL, "Fruit physically captured inside hollow catch bin!");
                    }
                } else {
                    binSettleTimer_ = 0.0f;
                    if (spd < sc_.jamSpeedThresh) activeFruit_.stuckTimerS += dt;
                    else activeFruit_.stuckTimerS = 0.0f;
                    if (activeFruit_.stuckTimerS >= sc_.jamTimeout || stateTimer_ > 5.5f) {
                        finalizeFruit(FruitOutcome::Jammed, stateTimer_ > 5.5f, false);
                        transitionTo(SimState::ERROR, "Fruit jammed on ramp/guide during transit!");
                    }
                }
            }
            break;
        }

        case SimState::FRUIT_ARRIVAL:
            if (stateTimer_ >= 0.25f) {
                kin_->commandS1(g_.s1AngClosed, false);
                transitionTo(SimState::GATE_CLOSING, "Closing S1 gate & rounded stopper pins back to 0°.");
            }
            break;

        case SimState::GATE_CLOSING:
            if (kin_->s1.currentDeg <= 3.0f || stateTimer_ > 1.2f) {
                kin_->commandS2(g_.s2AngW2, false);
                transitionTo(SimState::RESET, "Returning S2 guide to neutral 0° (1500 µs).");
            }
            break;

        case SimState::RESET:
            if ((kin_->s2.atTarget(1.5f) && stateTimer_ >= sc_.resetS) || stateTimer_ > 1.2f) {
                transitionTo(SimState::IDLE, "Cycle complete - ready for next queued orange.");
            }
            break;

        case SimState::ERROR:
            if (!queue_.empty() && stateTimer_ > 1.4f) {
                kin_->commandS1(g_.s1AngClosed, false);
                kin_->commandS2(g_.s2AngW2, false);
                activeFruit_.active = false;
                transitionTo(SimState::IDLE, "Auto-recovering FIFO queue after logged fault.");
            }
            break;
    }
}

} // namespace sim
