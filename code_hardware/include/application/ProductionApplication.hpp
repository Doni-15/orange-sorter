#pragma once

#include <cstdint>

#include "application/CooperativeAcquisition.hpp"
#include "application/FaultSupervisor.hpp"
#include "application/FruitPresenceTracker.hpp"
#include "application/OrangeSorter.hpp"
#include "application/SortingOutcomePipeline.hpp"
#include "application/UltrasonicSampler.hpp"
#include "cloud/CloudClient.hpp"
#include "cloud/NetworkTimeService.hpp"
#include "cloud/NetworkWorkerBridge.hpp"
#include "cloud/OfflineRecordQueue.hpp"
#include "hardware/ColorSensor.hpp"
#include "hardware/Display.hpp"
#include "hardware/GateActuator.hpp"
#include "hardware/SortingActuator.hpp"

namespace orange_sorter::application {

// Fail-closed readiness inputs evaluated every tick and before arming.
struct ProductionReadinessGates {
    bool productionTimingGateClosed = false;
    bool physicalCalibrationVerified = false;
    bool actualModelReady = false;
    bool colorSensorReady = false;
    bool sizeSensorReady = false;
    bool displayReady = false;
    bool networkWorkerStarted = false;
    bool hardwareFaultPinActive = false;
    bool localStopRequested = false;
    bool gatePathClear = false;
    bool downstreamClear = false;
    bool presenceDrained = false;
    uint32_t presencePingId = 0u;
    bool presenceSampleUpdated = false;
    bool staleCycleActive = false;
    hardware::ColorSensorError lastColorError = hardware::ColorSensorError::Ok;
    hardware::SizeSensorError lastSizeError = hardware::SizeSensorError::Ok;
    AcquisitionError lastAcquisitionError = AcquisitionError::Ok;
    bool cleanupFailed = false;
    classification::ClassifierError lastClassifierError = classification::ClassifierError::Ok;
    bool timingOverrunObserved = false;
};

struct ProductionAppConfig {
    cloud::NetworkTimeConfig network{};
    cloud::CloudClientConfig cloud{};
    cloud::OfflineQueueConfig offlineQueue{};
    FaultSupervisorConfig faultSupervisor{};
    uint32_t workerStallTimeoutMs = 10'000u;
};

struct ProductionAppDependencies {
    hardware::ColorSensor& colorSensor;
    UltrasonicSampler& ultrasonicSampler;
    CooperativeAcquisition& acquisition;
    FruitPresenceTracker& presenceTracker;
    hardware::GateActuator& gate;
    hardware::SortingActuator& guide;
    hardware::Display& display;
    OrangeSorter& sorter;
    SortingOutcomePipeline& pipeline;
    FaultSupervisor& faultSupervisor;
    cloud::NetworkWorkerBridge& networkBridge;
    cloud::NetworkTimeService& netTime;
    cloud::CloudClient& cloud;
    cloud::OfflineRecordQueue& offlineQueue;
    cloud::MonotonicClockPort clock;
    hardware::DisplayClockPort displayClock;
};

struct ProductionAppStatus {
    bool initialized = false;
    bool disarmed = true;
    bool canAuthorizeSorting = false;
    bool networkConfigured = false;
    bool cloudConfigured = false;
    SystemState sorterState = SystemState::Uninitialized;
    bool faultLatched = false;
    FailureClass activeFailureClass = FailureClass::None;
    FailureCode activeFailureCode = FailureCode::None;
    bool pipelineOrderingViolation = false;
    uint32_t missedPipelineSnapshots = 0u;
    bool workerStalled = false;
    bool wifiConnected = false;
    bool ntpSynchronized = false;
    bool blynkConnected = false;
    uint16_t offlineQueueOccupancy = 0u;
    hardware::SortingCountersSnapshot counters{};
    hardware::IncrementalFlushStats displayStats{};
    cloud::BridgeDiagnostics bridgeDiagnostics{};
    uint32_t lastTickDurationUs = 0u;
    uint32_t maxTickDurationUs = 0u;
    uint32_t tickCount = 0u;
};

struct ProductionTickResult {
    bool outcomeConsumed = false;
    bool pipelineOrderingViolation = false;
    bool displayChunkSent = false;
    bool displayFrameCompleted = false;
    uint32_t elapsedUs = 0u;
};

// Complete zero-heap production composition orchestrator (Core 1).
// Guarantees:
// - Boots strictly DISARMED; cannot bypass timing gate, physical calibration, or RF model readiness.
// - Enforces strict 1:1 lockstep between SortingOutcomePipeline::poll() and
//   FaultSupervisor::observePipeline() + OfflineRecordQueue::stepSync() (zero snapshot overwrite).
// - Uses Alt-O1 incremental 16-byte OLED flush (zero blocking full refresh during armed operation).
// - Communicates with Core-0 network worker purely through lock-free SPSC NetworkWorkerBridge.
class ProductionApplication {
public:
    explicit ProductionApplication(ProductionAppDependencies deps);
    ProductionApplication(const ProductionApplication&) = delete;
    ProductionApplication& operator=(const ProductionApplication&) = delete;

    bool begin(const ProductionAppConfig& config);
    bool requestArm(const ProductionReadinessGates& gates, bool localOperatorConfirmed);
    bool requestLocalStart(const ProductionReadinessGates& gates, bool localOperatorConfirmed,
                           bool acknowledgeFault);
    void disarm();
    ProductionTickResult tick(const ProductionReadinessGates& gates);

    SorterPermission effectiveSorterPermission() const { return effectivePermission_; }
    ProductionAppStatus status(const ProductionReadinessGates& gates) const;
    bool isDisarmed() const { return disarmed_; }

    static bool isNetworkAllowedState(SystemState state);

private:
    FaultObservationInput buildObservation(const ProductionReadinessGates& gates,
                                           uint32_t nowMs,
                                           bool armingRequested) const;
    void mergeObservedTelemetry(ProductionReadinessGates& observedGates);

    ProductionAppDependencies deps_;
    ProductionAppConfig config_{};
    SorterPermission effectivePermission_{};
    bool initialized_ = false;
    bool disarmed_ = true;
    bool networkConfigured_ = false;
    bool cloudConfigured_ = false;
    bool guideWasReady_ = false;
    uint32_t lastObservedPresencePingId_ = 0u;
    uint32_t lastObservedAcqAttemptId_ = 0u;
    bool lastObservedCleanupFailed_ = false;
    bool lastObservedAcqOverrun_ = false;
    bool faultOledStaged_ = false;
    FailureCode lastStagedFaultCode_ = FailureCode::None;
    bool lastStagedFaultOnline_ = false;
    uint32_t lastStagedFaultFrameSeq_ = 0u;
    uint32_t lastTickDurationUs_ = 0u;
    uint32_t maxTickDurationUs_ = 0u;
    uint32_t tickCount_ = 0u;
};

}  // namespace orange_sorter::application
