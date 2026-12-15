#pragma once

#include <cstdint>
#include <optional>

#include "application/ClassificationAdmission.hpp"
#include "application/FruitPresenceTracker.hpp"
#include "application/AcquisitionTiming.hpp"
#include "classification/SortingDecision.hpp"
#include "hardware/Display.hpp"
#include "hardware/SortingActuator.hpp"

#if defined(ORANGE_SORTER_NATIVE_FSM_TEST) && (defined(ARDUINO) || defined(ESP_PLATFORM))
#error The local sorting simulation binding must never be compiled for Arduino
#endif

namespace orange_sorter::cloud {
class CloudClient;
}

namespace orange_sorter::application {

class CooperativeAcquisition;
class UltrasonicSampler;

enum class SystemState : uint8_t {
    Uninitialized = 0, Idle, FruitDetected, Measuring, Classifying, PositioningGuide,
    ReleasingFruit, WaitingSettle, LoggingAndReset, Fault,
    GuideSettling, ClosingGate, WaitingClearance, ReturningGuide, Hold
};

enum class CycleDisposition : uint8_t { 
    Success, Rejected, Fault 
};

enum class CycleReason : uint8_t {
    None, StartupOccupied, Stop, Timing, Timeout, Presence, Sensor, Classification, Interlock, Actuator
};

// A local cycle outcome. No landing claim or persistent delivery guarantee.
struct CycleOutcome {
    uint32_t cycleId = 0;
    uint32_t uptimeMs = 0;
    CycleDisposition disposition = CycleDisposition::Fault;
    CycleReason reason = CycleReason::None;
    std::optional<uint32_t> attemptId;
    std::optional<models::FruitMeasurement> measurement;
    std::optional<models::ClassificationResult> labels;
    std::optional<classification::RoutingDecision> route;
    std::optional<float> guideCommandDeg;

    bool openAccepted = false;
    bool commandedOpen = false;
    bool chamberExit = false;
};

// Empirical timings must be supplied explicitly. The current binding is native only.
struct SortingPolicy {
    uint32_t motionTimeoutMs = 0;
    uint32_t acquisitionTimeoutMs = 0;
    uint32_t admissionAgeMs = 0;
    uint32_t decisionAgeMs = 0;
    uint32_t guideSettleMs = 0;
    uint32_t openAllowanceMs = 0;
    uint32_t holdMs = 0;
    uint32_t gateClearanceMs = 0;
    uint32_t releaseTimeoutMs = 0;
    uint32_t closedAllowanceMs = 0;
    uint32_t downstreamClearanceMs = 0;
};

struct SorterPermission {
    bool enabled = false;
    bool stop = false;
    bool hardwareFault = false;
    bool rehome = false;
    bool gatePathClear = false;
    bool downstreamClear = false;
};

struct SorterSensors {
    void* context = nullptr;
    std::optional<PresenceSample> (*presence)(void*) = nullptr;
    bool (*drainPresence)(void*) = nullptr;
    std::optional<uint32_t> (*start)(void*, const AcquisitionProfile&) = nullptr;
    std::optional<AcquisitionResult> (*poll)(void*) = nullptr;
    bool (*active)(void*) = nullptr;
    bool (*heldColorPhase)(void*) = nullptr;
    void (*abandon)(void*) = nullptr;
};

// Both paths share the same sampler and attempt owner; a mismatched sampler yields an unbound port.
SorterSensors buildSorterSensors(UltrasonicSampler& sampler, CooperativeAcquisition& acquisition);

struct LocalSortingBinding {
    SorterSensors sensors;
    FruitPresenceTracker& tracker;
    hardware::GateActuator& gate;
    hardware::SortingActuator& guide;
    const classification::IClassifier& classifier;
    AcquisitionProfile profile;
    SortingPolicy policy;
    SorterPermission (*permission)(void*) = nullptr;
    void* permissionContext = nullptr;
};

struct ProductionBindingTag {};

struct ProductionSortingBinding {
    SorterSensors sensors;
    FruitPresenceTracker& tracker;
    hardware::GateActuator& gate;
    hardware::SortingActuator& guide;
    const classification::IClassifier& classifier;
    AcquisitionProfile profile;
    SortingPolicy policy;
    SorterPermission (*permission)(void*) = nullptr;
    void* permissionContext = nullptr;
    bool productionTimingGateClosed = false;  // Fail-closed: OPEN by default
};

class OrangeSorter {
public:
    // The original composition remains at the disarmed boundary until the
    // production timing and physical authorization gates are closed.
    OrangeSorter() = default;
    OrangeSorter(
        hardware::ColorSensor&, 
        hardware::SizeSensor&, 
        hardware::GateActuator&,
        hardware::SortingActuator&, 
        hardware::Display&, 
        classification::IClassifier&, 
        cloud::CloudClient&
    );

    // Production composition binding (requires Physical calibration origin + closed timing gate
    // + explicit arming + ready classifier model before begin() can ever succeed).
    OrangeSorter(ProductionBindingTag, ProductionSortingBinding binding);
    
#if defined(ORANGE_SORTER_NATIVE_FSM_TEST)
    explicit OrangeSorter(LocalSortingBinding binding);
#endif
    OrangeSorter(const OrangeSorter&) = delete;
    OrangeSorter& operator=(const OrangeSorter&) = delete;

    bool begin();
    // Parameter preserved for API contract compatibility; internal scheduling reads monotonic millis()/micros().
    void tick(uint32_t nowMs);
    SystemState state() const { return state_; }
    bool running() const { return running_; }
    bool hasPendingOutcome() const { return outcome_.has_value(); }
    const hardware::SortingCountersSnapshot& counters() const { return counters_; }
    std::optional<CycleOutcome> takeOutcome();

    // Observed by the sole measurement owner to inhibit progress on a fault.
    bool measurementStopRequested() const;
    MeasurementHold measurementHold() const;

private:
    enum class Rehome : uint8_t { Gate, GateClosing, Guide, GuideReturning };
    void transition(SystemState state, uint32_t nowMs);
    void finish(CycleDisposition disposition, CycleReason reason, uint32_t nowMs);
    void rehome(uint32_t nowMs, SorterPermission permission);
    void processPresence(const PresenceUpdate&, uint32_t nowMs);
    void advance(uint32_t nowMs, SorterPermission permission);
    void classify(uint32_t nowMs);
    void advanceGuide(bool returning);
    void advanceGate(bool closing);
    bool gateClosed() const;
    bool guideAt(models::TargetBin bin) const;
    bool decisionMatchesBinding() const;
    bool decisionFresh(uint32_t nowMs) const;
    bool rehomeCanHold() const;
    bool fruitLive(uint32_t nowMs) const;
    bool emptyLive(uint32_t nowMs) const;
    bool inputsValid() const;
    bool stateDeadlineReached(uint32_t nowMs) const;
    bool checkMotionWindow();
    bool standbyStable(uint32_t nowMs);

    std::optional<LocalSortingBinding> io_;
    bool productionBinding_ = false;
    bool productionTimingGateClosed_ = false;
    SystemState state_ = SystemState::Uninitialized;
    hardware::SortingCountersSnapshot counters_{};
    AcquisitionTiming timing_;
    Rehome rehome_ = Rehome::Gate;
    bool running_ = false;
    uint32_t stateSinceMs_ = 0;
    uint32_t lastAttemptId_ = 0;
    uint32_t attemptBeganAtMs_ = 0;
    uint32_t attemptAdmittedAtMs_ = 0;
    std::optional<uint32_t> exitAtMs_;
    std::optional<uint32_t> standbySinceMs_;
    CycleOutcome cycle_{};
    std::optional<CycleOutcome> outcome_;
    std::optional<AcquisitionResult> attempt_;
};

}  // namespace orange_sorter::application
