#include "physics/PhysicsWorld.hpp"
#include <algorithm>
#include <cmath>

namespace sim {

void PhysicsWorld::init(const AppConfig& cfg) {
    g_ = cfg.geom;
    sc_ = cfg.sim;
    buildStaticColliders();
}

void PhysicsWorld::addStaticOBB_mm(const std::string& name, const glm::vec3& cMm, const glm::vec3& hMm,
                                   const glm::mat3& axes, float fric, float rest) {
    OBB mmBox;
    mmBox.center = cMm;
    mmBox.halfExtents = hMm;
    mmBox.axes = axes;
    mmBox.friction = fric;
    mmBox.restitution = rest;
    staticOBBsMm_.push_back(mmBox);

    OBB mBox = mmBox;
    mBox.center = mmToM(cMm);
    mBox.halfExtents = mmToM(hMm);
    staticColliders_.push_back({mBox, name});
}

void PhysicsWorld::buildStaticColliders() {
    staticColliders_.clear();
    staticOBBsMm_.clear();

    const glm::mat3 I3(1.0f);
    const glm::mat3 rampAxes = glm::mat3(g_.ramp.basisMat4());

    // 1. Tabletop Plane Z = [-10 .. 0]
    addStaticOBB_mm("Tabletop", {245.0f, 220.0f, -10.0f}, {500.0f, 500.0f, 10.0f}, I3, 0.35f, 0.20f);

    // 2. Inclined Ramp Deck + Liner (top surface strictly at h = 0.0 mm!)
    float sMidRamp = g_.rampCutLen * 0.5f;
    float deckThick = g_.tPly + g_.tLiner;
    addStaticOBB_mm("RampDeck_S-P02",
                    g_.ramp.toWorld(g_.xCenter, sMidRamp, -deckThick * 0.5f),
                    {g_.rampDeckW * 0.5f, g_.rampCutLen * 0.5f, deckThick * 0.5f},
                    rampAxes, 0.08f, 0.20f);

    // 3. Left & Right Ramp Cheeks + 3 mm EVA Damper Strips (inner containment X = 12..366 mm!)
    float cheekH = g_.cheekAboveLiner + 25.0f;
    addStaticOBB_mm("LeftCheek_EVA",
                    g_.ramp.toWorld(g_.fruitXMin + g_.tEva*0.5f - g_.tPly*0.5f, sMidRamp, g_.cheekAboveLiner*0.5f - 10.0f),
                    {(g_.tPly + g_.tEva)*0.5f, g_.rampCutLen*0.5f, cheekH*0.5f},
                    rampAxes, 0.30f, 0.15f);
    addStaticOBB_mm("RightCheek_EVA",
                    g_.ramp.toWorld(g_.fruitXMax - g_.tEva*0.5f + g_.tPly*0.5f, sMidRamp, g_.cheekAboveLiner*0.5f - 10.0f),
                    {(g_.tPly + g_.tEva)*0.5f, g_.rampCutLen*0.5f, cheekH*0.5f},
                    rampAxes, 0.30f, 0.15f);

    // 4. 2x Fixed Front Lane Dividers S-P12 (X=128 & X=250, Y=55..112, h=0..40 mm)
    for (int i = 0; i < 2; ++i) {
        float xd = (i == 0) ? g_.divX1 : g_.divX2;
        addStaticOBB_mm(i==0 ? "LaneDivider_L" : "LaneDivider_R",
                        g_.ramp.toWorld(xd, g_.divSlopeL * 0.5f, g_.divH * 0.5f),
                        {g_.divT * 0.5f, g_.divSlopeL * 0.5f, g_.divH * 0.5f},
                        rampAxes, 0.22f, 0.15f);
    }

    // 5. Overhead S2 Gantry Crossbar S-P10A (h = 108..117) & Front Guard S-P14 (h = 117..120)
    float yCrossMid = 0.5f * (g_.s2GantryYF + g_.s2GantryYR);
    addStaticOBB_mm("GantryCrossbar_S-P10A",
                    g_.ramp.toWorldAtY(g_.xCenter, yCrossMid, g_.s2GantryUnderH + g_.tPly*0.5f),
                    {g_.s2CrossW*0.5f, g_.s2CrossD*0.5f, g_.tPly*0.5f},
                    rampAxes, 0.20f, 0.20f);
    float sGuardMid = g_.ramp.sFromY(g_.guardYF) + g_.guardSlopeL * 0.5f;
    addStaticOBB_mm("FrontGuard_S-P14",
                    g_.ramp.toWorld(g_.xCenter, sGuardMid, g_.guardHBot + g_.tAcr*0.5f),
                    {g_.guardW*0.5f, g_.guardSlopeL*0.5f, g_.tAcr*0.5f},
                    rampAxes, 0.12f, 0.25f);

    // 6. S1 Stopper Block S-P08B (left of corridor, X < 132) & S-P08A Servo Post (right, X > 248)
    float sGate = g_.ramp.sFromY(g_.s1YGate);
    addStaticOBB_mm("S1_Stopper_S-P08B",
                    g_.ramp.toWorld(g_.s1StopX - g_.s1StopW*0.5f, sGate - 5.0f, g_.s1StopH*0.5f),
                    {g_.s1StopW*0.5f, g_.tPly*0.5f, g_.s1StopH*0.5f},
                    rampAxes, 0.18f, 0.20f);
    addStaticOBB_mm("S1_ServoPost_S-P08A",
                    g_.ramp.toWorld(g_.s1PivotX + 14.0f, sGate - 9.0f, g_.s1PostH*0.5f),
                    {g_.s1PostW*0.5f, g_.tPly*0.5f, g_.s1PostH*0.5f},
                    rampAxes, 0.22f, 0.20f);

    // 7. 3x TRUE HOLLOW 5-WALL COMMERCIAL SORTING BINS (W1, W2, W3) on Tabletop Z=0..75, Y=-45..115
    float yMid = 0.5f * (g_.binYF + g_.binYR);
    float hd   = g_.binOuterD * 0.5f;
    float t    = g_.binWall;
    float H    = g_.binOuterH;
    for (const auto& b : g_.bins) {
        float xMid = 0.5f * (b.xMin + b.xMax);
        float hw   = (b.xMax - b.xMin) * 0.5f;
        // Floor
        addStaticOBB_mm(b.id + "_Floor", {xMid, yMid, t*0.5f}, {hw, hd, t*0.5f}, I3, 0.42f, 0.10f);
        // Left & Right walls
        addStaticOBB_mm(b.id + "_WallL", {b.xMin + t*0.5f, yMid, H*0.5f}, {t*0.5f, hd, H*0.5f}, I3, 0.30f, 0.12f);
        addStaticOBB_mm(b.id + "_WallR", {b.xMax - t*0.5f, yMid, H*0.5f}, {t*0.5f, hd, H*0.5f}, I3, 0.30f, 0.12f);
        // Front & Rear walls
        addStaticOBB_mm(b.id + "_WallF", {xMid, g_.binYF + t*0.5f, H*0.5f}, {hw, t*0.5f, H*0.5f}, I3, 0.32f, 0.10f);
        addStaticOBB_mm(b.id + "_WallB", {xMid, g_.binYR - t*0.5f, H*0.5f}, {hw, t*0.5f, H*0.5f}, I3, 0.30f, 0.12f);
    }
}

void PhysicsWorld::spawnFruit(FruitBody& f, float initialLateralOffsetMm) const {
    f.active = true;
    f.stuckTimerS = 0.0f;
    f.releasedFromGate = false;
    f.outcome = FruitOutcome::InTransit;
    // Place orange smoothly inside the rear inlet of the hollow 4" PVC tunnel (s_rear - 25 mm)
    float sSpawn = g_.ramp.sFromY(g_.pvcYRear) - 22.0f;
    float rMm = f.diameterMm * 0.5f;
    float hCenter = g_.pvcWall + rMm + 1.0f;
    float xSpawn = std::clamp(g_.xCenter + initialLateralOffsetMm, g_.xCenter - 12.0f, g_.xCenter + 12.0f);
    f.posM = mmToM(g_.ramp.toWorld(xSpawn, sSpawn, hCenter));
    f.velM = glm::vec3(0.0f);
    f.omega = glm::vec3(0.0f);
    f.orient = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
}

bool PhysicsWorld::resolveSphereVsOBB(FruitBody& f, const OBB& obbM, const std::string& name,
                                      float fricScale, float restScale, float dt) {
    glm::vec3 d = f.posM - obbM.center;
    glm::vec3 loc(glm::dot(d, obbM.axes[0]), glm::dot(d, obbM.axes[1]), glm::dot(d, obbM.axes[2]));
    glm::vec3 cl = glm::clamp(loc, -obbM.halfExtents, obbM.halfExtents);
    glm::vec3 diff = loc - cl;
    float distSq = glm::dot(diff, diff);
    float r = f.radiusM();
    if (distSq >= r * r) return false;

    glm::vec3 nWorld;
    float pen = 0.0f;
    if (distSq > 1e-10f) {
        float dist = std::sqrt(distSq);
        glm::vec3 nLoc = diff / dist;
        nWorld = obbM.axes * nLoc;
        pen = r - dist;
    } else {
        // Sphere center inside OBB — push out along shallowest axis
        float bestPen = 1e9f;
        int bestAx = 2;
        float sign = 1.0f;
        for (int i = 0; i < 3; ++i) {
            float pPos = obbM.halfExtents[i] - loc[i];
            float pNeg = obbM.halfExtents[i] + loc[i];
            if (pPos < bestPen) { bestPen = pPos; bestAx = i; sign =  1.0f; }
            if (pNeg < bestPen) { bestPen = pNeg; bestAx = i; sign = -1.0f; }
        }
        nWorld = obbM.axes[bestAx] * sign;
        pen = bestPen + r;
    }

    // Positional correction (Baumgarte / projection)
    f.posM += nWorld * pen;
    glm::vec3 contactPtM = f.posM - nWorld * r;

    // Wall surface velocity at contact point (includes kinematic servo rotation w x r_arm!)
    glm::vec3 wallVel = obbM.velLinear + glm::cross(obbM.velAngular, contactPtM - obbM.pivot);
    glm::vec3 rArm = -nWorld * r;
    glm::vec3 relVel = (f.velM + glm::cross(f.omega, rArm)) - wallVel;
    float vn = glm::dot(relVel, nWorld);

    float invM = 1.0f / std::max(0.02f, f.massKg());
    float kI = 0.40f / std::clamp(f.oblate, 0.75f, 1.0f);
    float I  = kI * f.massKg() * r * r;
    float invI = 1.0f / std::max(1e-7f, I);

    float e = (f.restitutionOverride >= 0.0f) ? f.restitutionOverride : (obbM.restitution * restScale);
    if (vn > -0.08f) e = 0.0f; // Prevent resting jitter!

    float jn = 0.0f;
    if (vn < 0.0f) {
        jn = -(1.0f + e) * vn / invM;
        f.velM += nWorld * (jn * invM);
    }

    // Tangential Coulomb friction + rolling spin coupling!
    glm::vec3 vt = relVel - nWorld * vn;
    float vtLen = glm::length(vt);
    if (vtLen > 1e-5f) {
        glm::vec3 tDir = vt / vtLen;
        glm::vec3 rxT = glm::cross(rArm, tDir);
        float denom = invM + glm::dot(rxT, rxT) * invI;
        float jtUnc = -vtLen / std::max(1e-6f, denom);
        float mu = (f.frictionOverride >= 0.0f) ? f.frictionOverride : (obbM.friction * fricScale);
        float maxJt = mu * std::max(jn, f.massKg() * sc_.gravity * dt);
        float jt = std::clamp(jtUnc, -maxJt, maxJt);
        glm::vec3 impulseT = tDir * jt;
        f.velM  += impulseT * invM;
        f.omega += glm::cross(rArm, impulseT) * invI;
    }

    // Rolling resistance torque opposing spin (higher for oblate oranges!)
    float muRoll = sc_.rollingFriction * fricScale + (1.0f - f.oblate) * 0.14f;
    float omegaLen = glm::length(f.omega);
    if (omegaLen > 1e-4f) {
        float decel = muRoll * sc_.gravity / std::max(0.01f, r);
        float newLen = std::max(0.0f, omegaLen - decel * dt);
        f.omega *= (newLen / omegaLen);
    }

    diag_.activeContacts++;
    diag_.totalCollisionEvents++;
    diag_.contacts.push_back({mToMm(contactPtM), nWorld, mToMm(pen), name});
    return true;
}

bool PhysicsWorld::resolveSphereVsCapsule(FruitBody& f, const CapsuleCollider& capM, const std::string& name,
                                          float fricScale, float restScale, float dt) {
    glm::vec3 ab = capM.p1 - capM.p0;
    float ab2 = glm::dot(ab, ab);
    float t = (ab2 > 1e-10f) ? std::clamp(glm::dot(f.posM - capM.p0, ab) / ab2, 0.0f, 1.0f) : 0.0f;
    glm::vec3 closest = capM.p0 + ab * t;
    glm::vec3 diff = f.posM - closest;
    float distSq = glm::dot(diff, diff);
    float rSum = f.radiusM() + capM.radius;
    if (distSq >= rSum * rSum || distSq < 1e-12f) return false;

    float dist = std::sqrt(distSq);
    glm::vec3 nWorld = diff / dist;
    float pen = rSum - dist;
    f.posM += nWorld * pen;
    glm::vec3 contactPtM = f.posM - nWorld * f.radiusM();

    glm::vec3 wallVel = glm::cross(capM.velAngular, contactPtM - capM.pivot);
    glm::vec3 rArm = -nWorld * f.radiusM();
    glm::vec3 relVel = (f.velM + glm::cross(f.omega, rArm)) - wallVel;
    float vn = glm::dot(relVel, nWorld);

    float invM = 1.0f / std::max(0.02f, f.massKg());
    float I = (0.40f / std::clamp(f.oblate, 0.75f, 1.0f)) * f.massKg() * f.radiusM() * f.radiusM();
    float invI = 1.0f / std::max(1e-7f, I);
    float e = (vn < -0.08f) ? (capM.restitution * restScale) : 0.0f;
    float jn = 0.0f;
    if (vn < 0.0f) {
        jn = -(1.0f + e) * vn / invM;
        f.velM += nWorld * (jn * invM);
    }
    glm::vec3 vt = relVel - nWorld * vn;
    float vtLen = glm::length(vt);
    if (vtLen > 1e-5f) {
        glm::vec3 tDir = vt / vtLen;
        float mu = (f.frictionOverride >= 0.0f) ? f.frictionOverride : (capM.friction * fricScale);
        float maxJt = mu * std::max(jn, f.massKg() * sc_.gravity * dt);
        float jt = std::clamp(-vtLen / (invM + f.radiusM()*f.radiusM()*invI), -maxJt, maxJt);
        f.velM  += tDir * (jt * invM);
        f.omega += glm::cross(rArm, tDir * jt) * invI;
    }
    diag_.activeContacts++;
    diag_.totalCollisionEvents++;
    diag_.contacts.push_back({mToMm(contactPtM), nWorld, mToMm(pen), name});
    return true;
}

bool PhysicsWorld::resolveSphereVsHollowPVC(FruitBody& f, float fricScale, float restScale, float dt) {
    // EXACT ANALYTICAL HOLLOW 4" CLASS D PVC PIPE CONSTRAINT (Zero concave mesh snagging!)
    float pvcROutM = mmToM(g_.pvcOD * 0.5f);
    float pvcRInM  = mmToM(g_.pvcID * 0.5f);
    float pvcLenM  = mmToM(g_.pvcLen);
    float sFront   = g_.ramp.sFromY(g_.pvcYFront);
    glm::vec3 pOriginM = mmToM(g_.ramp.toWorld(g_.xCenter, sFront, g_.pvcOD * 0.5f));
    glm::mat3 rampAx   = glm::mat3(g_.ramp.basisMat4());
    glm::vec3 pipeAxis = rampAx[1]; // +Y_ramp (up-slope along pipe!)

    glm::vec3 rel = f.posM - pOriginM;
    float s = glm::dot(rel, pipeAxis);
    float rF = f.radiusM();
    if (s < -rF * 0.4f || s > pvcLenM + rF * 0.4f) return false;

    glm::vec3 radialVec = rel - pipeAxis * s;
    float rDist = glm::length(radialVec);

    // Case A: Fruit diameter EXCEEDS PVC inner bore (e.g., Failure Scenario: Oversized fruit jam!)
    if (rF >= pvcRInM - 0.0005f) {
        // Clamp radially to centerline & apply heavy jam friction!
        f.velM *= 0.25f;
        f.omega *= 0.25f;
        diag_.activeContacts++;
        diag_.illegalOverlapDetected = true;
        diag_.contacts.push_back({f.posMm(), -pipeAxis, mToMm(rF - pvcRInM), "PVC_Bore_JAM!"});
        return true;
    }

    // Case B: Fruit inside hollow bore (normal operation!)
    if (rDist < pvcROutM) {
        float maxCenterR = pvcRInM - rF;
        if (rDist > maxCenterR && rDist > 1e-6f) {
            glm::vec3 nIn = -radialVec / rDist; // Pushes smoothly inward toward pipe centerline (self-centering!)
            float pen = rDist - maxCenterR;
            f.posM += nIn * pen;
            glm::vec3 contactPtM = f.posM - nIn * rF;
            glm::vec3 rArm = -nIn * rF;
            glm::vec3 relVel = f.velM + glm::cross(f.omega, rArm);
            float vn = glm::dot(relVel, nIn);
            float invM = 1.0f / std::max(0.02f, f.massKg());
            float I = (0.40f / std::clamp(f.oblate, 0.75f, 1.0f)) * f.massKg() * rF * rF;
            float invI = 1.0f / std::max(1e-7f, I);
            float e = (vn < -0.10f) ? (0.20f * restScale) : 0.0f;
            float jn = 0.0f;
            if (vn < 0.0f) {
                jn = -(1.0f + e) * vn / invM;
                f.velM += nIn * (jn * invM);
            }
            glm::vec3 vt = relVel - nIn * vn;
            float vtLen = glm::length(vt);
            if (vtLen > 1e-5f) {
                glm::vec3 tDir = vt / vtLen;
                float mu = (f.frictionOverride >= 0.0f) ? f.frictionOverride : (0.12f * fricScale);
                float maxJt = mu * std::max(jn, f.massKg() * sc_.gravity * dt);
                float jt = std::clamp(-vtLen / (invM + rF*rF*invI), -maxJt, maxJt);
                f.velM  += tDir * (jt * invM);
                f.omega += glm::cross(rArm, tDir * jt) * invI;
            }
            // Rolling resistance inside PVC
            float muRoll = sc_.rollingFriction * fricScale + (1.0f - f.oblate) * 0.14f;
            float wLen = glm::length(f.omega);
            if (wLen > 1e-4f) {
                float decel = muRoll * sc_.gravity / std::max(0.01f, rF);
                f.omega *= std::max(0.0f, wLen - decel * dt) / wLen;
            }
            diag_.activeContacts++;
            diag_.totalCollisionEvents++;
            diag_.contacts.push_back({mToMm(contactPtM), nIn, mToMm(pen), "HollowPVC_InnerBore"});
            return true;
        }
    }
    return false;
}

void PhysicsWorld::step(float fixedDt, FruitBody& fruit, const Kinematics& kin,
                        std::vector<FruitBody>& settledFruits,
                        float globalFrictionScale, float globalRestitutionScale) {
    diag_.activeContacts = 0;
    diag_.contacts.clear();
    diag_.illegalOverlapDetected = false;

    // 0. True dynamic multi-body settling for oranges already seated inside the 3 hollow bins!
    //    Allows settled oranges to roll aside gently & absorb impact momentum when a new orange lands!
    auto constrainToHollowBin = [&](FruitBody& sf) {
        glm::vec3 pMm = sf.posMm();
        float rMm = sf.diameterMm * 0.5f;
        float t = g_.binWall;
        // Identify which bin owns this settled fruit (by closest bin X center)
        int bIdx = 1;
        float bestDx = 1e9f;
        for (size_t i = 0; i < g_.bins.size() && i < 3; ++i) {
            float xc = 0.5f * (g_.bins[i].xMin + g_.bins[i].xMax);
            float dx = std::fabs(pMm.x - xc);
            if (dx < bestDx) { bestDx = dx; bIdx = (int)i; }
        }
        const auto& b = g_.bins[bIdx];
        float xLo = b.xMin + t + rMm, xHi = b.xMax - t - rMm;
        float yLo = g_.binYF + t + rMm, yHi = g_.binYR - t - rMm;
        float zLo = g_.binZBot + t + rMm;
        if (pMm.x < xLo) { pMm.x = xLo; if (sf.velM.x < 0.0f) sf.velM.x *= -0.10f; }
        if (pMm.x > xHi) { pMm.x = xHi; if (sf.velM.x > 0.0f) sf.velM.x *= -0.10f; }
        if (pMm.y < yLo) { pMm.y = yLo; if (sf.velM.y < 0.0f) sf.velM.y *= -0.10f; }
        if (pMm.y > yHi) { pMm.y = yHi; if (sf.velM.y > 0.0f) sf.velM.y *= -0.10f; }
        if (pMm.z < zLo) {
            pMm.z = zLo;
            if (sf.velM.z < 0.0f) sf.velM.z = 0.0f;
            sf.velM.x *= (1.0f - 4.5f * fixedDt);
            sf.velM.y *= (1.0f - 4.5f * fixedDt);
        }
        sf.posM = mmToM(pMm);
    };

    auto resolveFruitPair = [&](FruitBody& a, FruitBody& b) {
        glm::vec3 d = a.posM - b.posM;
        float minD = a.radiusM() + b.radiusM();
        float d2 = glm::dot(d, d);
        if (d2 >= minD * minD) return;
        glm::vec3 n = (d2 > 1e-10f) ? (d / std::sqrt(d2)) : glm::vec3(0.0f, 0.0f, 1.0f);
        // Realistic buckling symmetry-break for nearly coaxial orange-on-orange impacts inside a wide bin
        // (real oranges with stem/navel asymmetry never stay locked in an exact 0.000 mm 1D billiard column!)
        if (std::fabs(n.x) < 0.05f) {
            float dirX = (((a.fruitId + b.fruitId) % 2) == 0) ? 0.14f : -0.14f;
            n = glm::normalize(glm::vec3(n.x + dirX, n.y, n.z));
        }
        float pen = minD - std::sqrt(std::max(d2, 1e-10f));
        float invA = 1.0f / std::max(0.05f, a.massKg());
        float invB = 1.0f / std::max(0.05f, b.massKg());
        float invSum = invA + invB;
        a.posM += n * (pen * (invA / invSum));
        b.posM -= n * (pen * (invB / invSum));

        glm::vec3 relV = a.velM - b.velM;
        float vn = glm::dot(relV, n);
        if (vn < 0.0f) {
            float e = (vn < -0.12f) ? 0.08f : 0.0f; // Soft orange-peel damping (zero catapult!)
            float j = -(1.0f + e) * vn / invSum;
            a.velM += n * (j * invA);
            b.velM -= n * (j * invB);
            // Tangential peel-on-peel friction
            glm::vec3 vt = relV - n * vn;
            float vtLen = glm::length(vt);
            if (vtLen > 1e-5f) {
                float jt = std::min(0.28f * j, vtLen / invSum);
                glm::vec3 tDir = vt / vtLen;
                a.velM -= tDir * (jt * invA);
                b.velM += tDir * (jt * invB);
            }
        }
    };

    for (auto& sf : settledFruits) {
        if (!sf.active) continue;
        sf.velM.z -= sc_.gravity * fixedDt;
        sf.velM *= (1.0f - 2.0f * fixedDt);
        sf.posM += sf.velM * fixedDt;
    }
    for (int it = 0; it < 2; ++it) {
        for (size_t i = 0; i < settledFruits.size(); ++i) {
            if (!settledFruits[i].active) continue;
            for (size_t j = i + 1; j < settledFruits.size(); ++j) {
                if (!settledFruits[j].active) continue;
                resolveFruitPair(settledFruits[i], settledFruits[j]);
            }
            constrainToHollowBin(settledFruits[i]);
        }
    }

    if (!fruit.active) {
        diag_.fruitSpeedMmS = 0.0f;
        diag_.fruitAngularVelRadS = 0.0f;
        return;
    }

    // 1. Gravity integration (SI Z-Up: g = -9.81 m/s^2 in Z)
    fruit.velM.z -= sc_.gravity * fixedDt;

    // Mild aerodynamic drag + oblate tumble perturbation
    fruit.velM *= (1.0f - 0.08f * fixedDt);

    // Advance position & orientation quaternion
    fruit.posM += fruit.velM * fixedDt;
    float wMag = glm::length(fruit.omega);
    if (wMag > 1e-5f) {
        glm::quat dq = glm::angleAxis(wMag * fixedDt, fruit.omega / wMag);
        fruit.orient = glm::normalize(dq * fruit.orient);
    }

    // 2. Build live synced kinematic OBB & Rounded Stopper Pin Capsule colliders in SI meters from Kinematics!
    OBB s1M = kin.buildS1GateBladeOBB_mm();
    s1M.center = mmToM(s1M.center);
    s1M.halfExtents = mmToM(s1M.halfExtents);
    s1M.pivot = mmToM(s1M.pivot);

    std::vector<CapsuleCollider> pinsMm;
    kin.buildS1StopperPinCapsules_mm(pinsMm);
    std::vector<CapsuleCollider> pinsM;
    pinsM.reserve(pinsMm.size());
    for (auto c : pinsMm) {
        c.p0 = mmToM(c.p0); c.p1 = mmToM(c.p1);
        c.radius = mmToM(c.radius);
        c.pivot = mmToM(c.pivot);
        pinsM.push_back(c);
    }

    std::vector<OBB> s2Mm;
    kin.buildS2ChuteOBBs_mm(s2Mm);
    std::vector<OBB> s2M;
    s2M.reserve(s2Mm.size());
    for (auto b : s2Mm) {
        b.center = mmToM(b.center);
        b.halfExtents = mmToM(b.halfExtents);
        b.pivot = mmToM(b.pivot);
        s2M.push_back(b);
    }

    // 3. Multi-pass iterative contact resolution (prevents corner tunneling!)
    for (int iter = 0; iter < 3; ++iter) {
        resolveSphereVsHollowPVC(fruit, globalFrictionScale, globalRestitutionScale, fixedDt);
        resolveSphereVsOBB(fruit, s1M, "Kinematic_S1_Gate", globalFrictionScale, globalRestitutionScale, fixedDt);
        for (size_t i = 0; i < pinsM.size(); ++i) {
            resolveSphereVsCapsule(fruit, pinsM[i], i==0 ? "Kinematic_S1_StopperPin_L" : "Kinematic_S1_StopperPin_R",
                                   globalFrictionScale, globalRestitutionScale, fixedDt);
        }
        for (size_t i = 0; i < s2M.size(); ++i) {
            resolveSphereVsOBB(fruit, s2M[i], i==0 ? "Kinematic_S2_WallL" : "Kinematic_S2_WallR",
                               globalFrictionScale, globalRestitutionScale, fixedDt);
        }
        for (const auto& sc : staticColliders_) {
            resolveSphereVsOBB(fruit, sc.obbM, sc.name, globalFrictionScale, globalRestitutionScale, fixedDt);
        }
        // Real mass-weighted damped fruit-to-settled-fruit sphere collisions inside bins!
        for (auto& other : settledFruits) {
            if (!other.active) continue;
            resolveFruitPair(fruit, other);
            constrainToHollowBin(other);
        }
    }

    // 4. Diagnostics & Clearance telemetry
    diag_.fruitSpeedMmS = mToMm(glm::length(fruit.velM));
    diag_.fruitAngularVelRadS = glm::length(fruit.omega);
    float s1Dist = glm::length(fruit.posMm() - mToMm(s1M.center)) - fruit.diameterMm * 0.5f;
    diag_.minClearanceMm = std::max(0.0f, s1Dist);
}

FruitOutcome PhysicsWorld::evaluateBinOutcome(const FruitBody& f) const {
    glm::vec3 p = f.posMm();
    float r = f.diameterMm * 0.5f;
    // Must be physically BELOW the ramp lip/deck (never prematurely triggered while still rolling on ramp!)
    bool belowRampDeck = (p.y < g_.ramp.yLip - 2.0f)
                      || (p.z < g_.ramp.zDeckAtY(p.y) - 6.0f);
    // Inside hollow bin X/Y footprint & height envelope (supports Layer-1 floor AND Layer-2 stacked oranges!)
    if (belowRampDeck && p.z < g_.binOuterH + r + 18.0f &&
        p.y >= g_.binYF - 5.0f && p.y <= g_.binYR + 5.0f) {
        for (size_t i = 0; i < g_.bins.size() && i < 3; ++i) {
            if (p.x >= g_.bins[i].xMin && p.x <= g_.bins[i].xMax) {
                if (i == 0) return FruitOutcome::LandedW1;
                if (i == 1) return FruitOutcome::LandedW2;
                return FruitOutcome::LandedW3;
            }
        }
    }
    // Dropped outside bins onto tabletop
    if (p.z < g_.binOuterH * 0.7f && (p.y < g_.binYF - 8.0f || p.x < g_.fruitXMin - 5.0f || p.x > g_.fruitXMax + 5.0f)) {
        return FruitOutcome::DroppedOutside;
    }
    return FruitOutcome::InTransit;
}

void PhysicsWorld::drawColliders(LineBatch& lines, const Kinematics& kin,
                                 bool showStatic, bool showKinematic, bool showContacts) const {
    if (showStatic) {
        for (const auto& b : staticOBBsMm_) {
            lines.addBoxWire(b.center, b.halfExtents, b.axes, {0.10f, 0.55f, 0.85f, 0.55f});
        }
        // Hollow PVC inner bore rings (proves hollow physics collider!)
        float sFront = g_.ramp.sFromY(g_.pvcYFront);
        glm::mat3 rampAx = glm::mat3(g_.ramp.basisMat4());
        for (int k = 0; k <= 4; ++k) {
            float sk = sFront + (g_.pvcLen * k) / 4.0f;
            glm::vec3 c = g_.ramp.toWorld(g_.xCenter, sk, g_.pvcOD * 0.5f);
            lines.addCircle(c, rampAx[0], rampAx[2], g_.pvcID * 0.5f, 28, {0.10f, 0.75f, 0.45f, 0.85f});
        }
    }
    if (showKinematic) {
        OBB s1 = kin.buildS1GateBladeOBB_mm();
        lines.addBoxWire(s1.center, s1.halfExtents, s1.axes, {0.95f, 0.25f, 0.15f, 0.95f});
        // Visualize synced rounded stopper pin capsule colliders!
        std::vector<CapsuleCollider> pins;
        kin.buildS1StopperPinCapsules_mm(pins);
        for (const auto& c : pins) {
            glm::vec3 ax = glm::normalize(c.p1 - c.p0);
            glm::vec3 ref = (std::fabs(ax.z) < 0.9f) ? glm::vec3(0,0,1) : glm::vec3(1,0,0);
            glm::vec3 u = glm::normalize(glm::cross(ax, ref));
            glm::vec3 v = glm::cross(ax, u);
            lines.addCircle(c.p0, u, v, c.radius, 16, {0.98f, 0.80f, 0.10f, 1.0f});
            lines.addCircle(c.p1, u, v, c.radius, 16, {0.98f, 0.80f, 0.10f, 1.0f});
            lines.addLine(c.p0 + u*c.radius, c.p1 + u*c.radius, {0.98f, 0.80f, 0.10f, 1.0f});
            lines.addLine(c.p0 - u*c.radius, c.p1 - u*c.radius, {0.98f, 0.80f, 0.10f, 1.0f});
        }
        std::vector<OBB> s2;
        kin.buildS2ChuteOBBs_mm(s2);
        for (const auto& b : s2) {
            lines.addBoxWire(b.center, b.halfExtents, b.axes, {0.95f, 0.50f, 0.05f, 0.95f});
        }
    }
    if (showContacts) {
        for (const auto& c : diag_.contacts) {
            glm::vec4 col = (c.penetrationMm > 2.0f) ? glm::vec4(1,0,0,1) : glm::vec4(0.15f, 0.90f, 0.25f, 1.0f);
            lines.addArrow(c.pointMm, c.pointMm + c.normal * 28.0f, col, 6.0f);
        }
    }
}

} // namespace sim
