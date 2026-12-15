#pragma once
#include <deque>
#include <random>
#include <string>
#include <vector>
#include "core/Config.hpp"
#include "core/Logger.hpp"
#include "mechanical/Kinematics.hpp"
#include "physics/PhysicsWorld.hpp"
#include "simulation/SensorSimulator.hpp"

namespace sim {

enum class SimState {
    IDLE = 0,
    FRUIT_LOADING,
    FRUIT_DETECTED,
    FRUIT_STABILIZING,
    COLOR_SAMPLING,
    SIZE_MEASUREMENT,
    CLASSIFICATION,
    GUIDE_POSITIONING,
    GUIDE_SETTLING,
    GATE_OPENING,
    FRUIT_RELEASE,
    FRUIT_TRANSIT,
    FRUIT_ARRIVAL,
    GATE_CLOSING,
    RESET,
    ERROR
};

enum class SimMode {
    Physics = 0,
    Demonstration = 1
};

// STRICTLY INDEPENDENT MATURITY & SIZE CONTROLS (Section 7 & 8 — zero fake correlation!)
enum class MaturityMode {
    Mentah = 0,
    SetengahMatang = 1,
    Matang = 2,
    Random = 3,
    Cycle = 4
};

enum class SizeMode {
    Kecil = 0,      // ~55 mm (< 6.0 cm)
    Sedang = 1,     // ~70 mm (6.0..8.0 cm)
    Besar = 2,      // ~85 mm (> 8.0 cm)
    Custom = 3,     // user custom slider 50..90 mm
    Random = 4      // independent uniform/discrete random across 52..88 mm
};

struct FailureFlags {
    bool guideNotReady          = false;
    bool gateOpensTooEarly      = false;
    bool gateClosesTooEarly     = false;
    bool fruitStuckInTunnel     = false;
    bool fruitStuckAtGate       = false;
    bool servoS1Stalled         = false;
    bool servoS2Stalled         = false;
    bool servoS2AngularError    = false;
    float s2ErrorDeg            = 14.0f;
    bool sensorReadFailure      = false;
    bool wifiDisconnected       = false;
    float frictionMultiplier    = 1.0f;
    float restitutionMultiplier = 1.0f;
};

// STRICT STATISTICAL INTEGRITY (Section 10):
//   Separates Synthetic Classification Accuracy, Mechanical Routing Accuracy, and End-to-End Sorting Accuracy!
//   NEVER drops failed fruits from denominators!
struct SortingStats {
    int totalFruits = 0;
    int countW1 = 0, countW2 = 0, countW3 = 0;

    // 1. Classification Matrix [trueCategory 0..2][predictedCategory 0..2] (SYNTHETIC / SCRIPTED MOCK!)
    int classCM[3][3] = {{0}};
    int classifiedCount = 0;
    int classCorrect = 0;
    int unclassifiedCount = 0;

    // 2. Mechanical Routing Matrix [commandedBin 0..2][actualLandedBin 0..2]
    int mechCM[3][3] = {{0}};
    int mechAttempted = 0;
    int mechCorrect = 0;

    // 3. End-to-End Outcomes (every fruit accounted for — sum equals totalFruits!)
    int endToEndCorrect = 0;
    int wrongBinCount = 0;
    int jammedCount = 0;
    int droppedOutsideCount = 0;
    int timeoutCount = 0;

    float syntheticClassificationAccPct() const {
        return totalFruits > 0 ? (100.0f * classCorrect / totalFruits) : 0.0f;
    }
    float mechanicalRoutingAccPct() const {
        return mechAttempted > 0 ? (100.0f * mechCorrect / mechAttempted) : 0.0f;
    }
    float endToEndSortingAccPct() const {
        return totalFruits > 0 ? (100.0f * endToEndCorrect / totalFruits) : 0.0f;
    }
};

struct FruitSpawnConfig {
    MaturityMode maturityMode = MaturityMode::Cycle;
    SizeMode     sizeMode     = SizeMode::Sedang;
    float customDiameterMm = 70.0f;
    float customMassG      = 180.0f;
    float oblate           = 1.0f;
    float lateralOffsetMm  = 0.0f;
    uint32_t randomSeed    = 42;
};

// Concrete resolved fruit specification stored inside the FIFO queue
struct QueuedFruit {
    int   category = 0;        // 0=Mentah, 1=Set.Matang, 2=Matang
    float diameterMm = 70.0f;
    float massG = 180.0f;
    float oblate = 1.0f;
    float lateralOffsetMm = 0.0f;
};

struct FruitRecordSummary {
    int   fruitId = 0;
    int   trueCategory = 0;
    int   predictedCategory = -1;
    int   commandedBin = -1;
    int   actualLandedBin = -1; // 0=W1, 1=W2, 2=W3, -1=not landed
    float diameterMm = 70.0f;
    std::string sizeCategory = "—";
    FruitOutcome outcome = FruitOutcome::InTransit;
};

class SortingController {
public:
    static constexpr size_t kMaxQueueCapacity = 60;

    void init(const AppConfig& cfg, Kinematics* kin, PhysicsWorld* phys, Logger* log);

    // FIFO Queue API (NEVER drops clicks while busy; rejects cleanly with feedback if full!)
    bool enqueueConfiguredFruit();                                       // Uses current MaturityMode & SizeMode independently!
    bool enqueueCategoryWithCurrentSize(int explicitCategory);           // 1-click Mentah/Set.Matang/Matang using independent SizeMode!
    bool enqueueExactFruit(const QueuedFruit& qf);                       // Direct explicit enqueue
    int  enqueue3Mix();                                                  // 1 Mentah + 1 Set.Matang + 1 Matang (independent size!)
    int  enqueue9FullCombinations();                                     // ALL 9 (3 Maturities x 3 Sizes [55, 70, 85 mm])!
    int  enqueueBalancedMix(int perClassCount);                          // 15 Integration (5/5/5) or 30 Balanced (10/10/10) using seeded RNG!

    void reseedRng(uint32_t seed);
    void clearQueue();
    void resetAll();

    void update(float frameDt);
    void stepOnceFixed();

    SimState state() const { return state_; }
    static const char* stateName(SimState s);
    static const char* categoryName(int cat);
    static const char* binName(int binIdx);

    const FruitBody& activeFruit() const { return activeFruit_; }
    const FruitRecordSummary& activeSummary() const { return activeSummary_; }
    const FruitRecordSummary& lastFinishedSummary() const { return lastFinishedSummary_; }
    const std::vector<FruitBody>& settledFruits() const { return settledFruits_; }
    const std::deque<QueuedFruit>& queue() const { return queue_; }
    size_t queueSize() const { return queue_.size(); }
    bool   queueFullWarning() const { return queueFullWarning_; }

    const SensorSimulator& sensors() const { return sensors_; }
    const SortingStats& stats() const { return stats_; }
    float simTimeSec() const { return simTime_; }
    std::string simulatedTimestampStr() const;

    // Public control knobs bound cleanly to ImGui
    SimMode          mode = SimMode::Physics;
    bool             playing = true;
    float            playbackSpeed = 1.0f;
    FailureFlags     failures;
    FruitSpawnConfig spawnCfg;

private:
    GeometrySpec  g_;
    SimConfig     sc_;
    Kinematics*   kin_  = nullptr;
    PhysicsWorld* phys_ = nullptr;
    Logger*       log_  = nullptr;

    SensorSimulator         sensors_;
    SimState                state_ = SimState::IDLE;
    float                   stateTimer_ = 0.0f;
    float                   binSettleTimer_ = 0.0f;
    float                   simTime_ = 0.0f;
    float                   physicsAccum_ = 0.0f;
    int                     nextFruitId_ = 1;
    int                     cycleCatCursor_ = 0;
    float                   demoParam_ = 0.0f;
    bool                    queueFullWarning_ = false;
    std::mt19937            rng_{42};
    std::deque<QueuedFruit> queue_;

    FruitBody               activeFruit_;
    FruitRecordSummary      activeSummary_;
    FruitRecordSummary      lastFinishedSummary_;
    std::vector<FruitBody>  settledFruits_;
    SortingStats            stats_;

    int   resolveMaturity(MaturityMode mm);
    void  resolveSizeAndMass(SizeMode sm, float& outDiamMm, float& outMassG);
    void  startQueuedFruit(const QueuedFruit& qf);
    void  transitionTo(SimState next, const std::string& reason);
    void  tickFixed(float dt);
    void  updateDemonstrationTrajectory(float dt);
    void  finalizeFruit(FruitOutcome outcome, bool isTimeout = false, bool isUnclassified = false);
    float targetS2AngleForClass(int cls) const;
};

} // namespace sim
