#include "application/ProductionApplication.hpp"

#include <Arduino.h>

namespace orange_sorter::application {
namespace {

uint32_t readMs(const cloud::MonotonicClockPort& clk) {
    return clk.bound() ? clk.nowMs(clk.context) : millis();
}

uint32_t readUs(const cloud::MonotonicClockPort& clk) {
    return clk.bound() ? clk.nowUs(clk.context) : micros();
}

}  // namespace

ProductionApplication::ProductionApplication(ProductionAppDependencies deps) : deps_(deps) {}

bool ProductionApplication::isNetworkAllowedState(SystemState state) {
    switch (state) {
        case SystemState::Uninitialized:
        case SystemState::Idle:
        case SystemState::Hold:
        case SystemState::Fault:
            return true;
        default:
            return false;
    }
}

bool ProductionApplication::begin(const ProductionAppConfig& config) {
    config_ = config;
    initialized_ = false;
    disarmed_ = true;  // Strictly fail-closed DISARMED on every boot/begin.
    networkConfigured_ = false;
    cloudConfigured_ = false;
    effectivePermission_ = SorterPermission{};
    faultOledStaged_ = false;
    lastStagedFaultCode_ = FailureCode::None;
    lastStagedFaultOnline_ = false;
    lastTickDurationUs_ = 0u;
    maxTickDurationUs_ = 0u;
    tickCount_ = 0u;

    if (deps_.faultSupervisor.begin(config_.faultSupervisor) != FaultSupervisorError::Ok) {
        return false;
    }
    if (deps_.offlineQueue.begin(config_.offlineQueue) != cloud::QueueError::Ok) {
        return false;
    }

    // Network & Cloud configs may legitimately be placeholder/unconfigured for offline-first boot;
    // local sorting and diagnostics MUST remain operational without WiFi/Blynk credentials.
    networkConfigured_ = (deps_.netTime.begin(config_.network) == cloud::NetworkError::Ok);
    cloudConfigured_ = (deps_.cloud.begin(config_.cloud) == cloud::CloudError::Ok);

    initialized_ = true;
    return true;
}

FaultObservationInput ProductionApplication::buildObservation(const ProductionReadinessGates& gates,
                                                              uint32_t nowMs,
                                                              bool armingRequested) const {
    const auto netSnap = deps_.netTime.status();
    const auto cloudSnap = deps_.cloud.status();
    const auto queueSnap = deps_.offlineQueue.status();
    const bool armedEffective = armingRequested ? true : !disarmed_;

    FaultObservationInput obs{};
    obs.nowMs = nowMs;
    obs.sorterState = deps_.sorter.state();
    obs.acquisitionActive = deps_.acquisition.active();
    obs.hasPendingOutcome = deps_.pipeline.hasPendingLog();
    obs.staleCycleActive = gates.staleCycleActive;
    obs.presence = deps_.presenceTracker.view(nowMs);
    obs.presencePingId = gates.presencePingId;
    obs.presenceSampleUpdated = gates.presenceSampleUpdated;
    obs.gateReady = deps_.gate.isReady();
    obs.gateState = deps_.gate.state();
    obs.gateMoving = deps_.gate.isMoving();
    obs.guideReady = deps_.guide.isReady();
    obs.guideMoving = deps_.guide.isMoving();
    obs.guideAngleDeg = deps_.guide.currentAngleDeg();
    obs.measurementHoldAllowsWire = deps_.sorter.measurementHold().allowsWire();
    obs.remotePaused = deps_.cloud.isRemotePaused();

    obs.health.colorSensorReady = gates.colorSensorReady;
    obs.health.lastColorError = gates.lastColorError;
    obs.health.sizeSensorReady = gates.sizeSensorReady;
    obs.health.lastSizeError = gates.lastSizeError;
    obs.health.lastAcquisitionError = gates.lastAcquisitionError;
    obs.health.cleanupFailed = gates.cleanupFailed;
    obs.health.calibrationReady = gates.physicalCalibrationVerified;
    obs.health.modelReady = gates.actualModelReady;
    obs.health.lastClassifierError = gates.lastClassifierError;
    obs.health.hardwareFaultPinActive = gates.hardwareFaultPinActive;
    obs.health.guideFaultActive = (!deps_.guide.isReady() && armedEffective &&
                                   deps_.gate.state() != hardware::GateState::Detached);
    obs.health.timingOverrunObserved = gates.timingOverrunObserved;
    obs.health.productionTimingGateClosed = gates.productionTimingGateClosed;
    obs.health.productionArmed = armedEffective;
    obs.health.localStopRequested = gates.localStopRequested;
    obs.health.gatePathClear = gates.gatePathClear;
    obs.health.downstreamClear = gates.downstreamClear;
    obs.health.presenceDrained = gates.presenceDrained;
    obs.health.wifiConnected = netSnap.wifiConnected;
    obs.health.ntpSynchronized = netSnap.ntpSynchronized;
    obs.health.blynkConnected = cloudSnap.blynkConnected;
    obs.health.lastBlynkFailure = cloudSnap.lastFailure;
    obs.health.serialBackpressureActive = deps_.pipeline.hasPendingLog();
    obs.health.offlineQueueOverflow = queueSnap.overflowOccurred;
    obs.health.offlineQueueOccupancy = queueSnap.occupancy;
    return obs;
}

bool ProductionApplication::requestArm(const ProductionReadinessGates& gates, bool localOperatorConfirmed) {
    if (!initialized_ || !localOperatorConfirmed) {
        return false;
    }
    if (!gates.productionTimingGateClosed ||
        !gates.physicalCalibrationVerified ||
        !gates.actualModelReady ||
        !gates.colorSensorReady ||
        !gates.sizeSensorReady ||
        gates.hardwareFaultPinActive ||
        gates.localStopRequested ||
        deps_.faultSupervisor.hasLatchedFault()) {
        disarmed_ = true;
        deps_.faultSupervisor.disarm();
        return false;
    }

    // Atomically validate all 10 local arming/clearance gates & clear FaultSupervisor::snapshot_.disarmed
    // via FaultSupervisor::attemptRecovery() so ProductionApplication and FaultSupervisor never split-brain.
    const uint32_t nowMs = readMs(deps_.clock);
    RecoveryRequestInput req{};
    req.current = buildObservation(gates, nowMs, true);
    req.localOperatorRecoveryAck = localOperatorConfirmed;
    req.localRehomeAuthorized = localOperatorConfirmed;
    req.remoteAutoEnableRequested = false;

    const auto rep = deps_.faultSupervisor.attemptRecovery(req);
    if (!rep.allowed || deps_.faultSupervisor.isDisarmed()) {
        disarmed_ = true;
        deps_.faultSupervisor.disarm();
        effectivePermission_ = SorterPermission{};
        return false;
    }

    disarmed_ = false;
    effectivePermission_ = deps_.faultSupervisor.computeEffectiveSorterPermission(deps_.cloud, req.current);
    return true;
}

void ProductionApplication::disarm() {
    disarmed_ = true;
    deps_.faultSupervisor.disarm();
    effectivePermission_.enabled = false;
    effectivePermission_.stop = true;
    effectivePermission_.rehome = false;
}

ProductionTickResult ProductionApplication::tick(const ProductionReadinessGates& gates) {
    ProductionTickResult result{};
    if (!initialized_) {
        return result;
    }

    const uint32_t startedUs = readUs(deps_.clock);
    const uint32_t nowMs = readMs(deps_.clock);

    // 1. Drain latest Core-0 worker status snapshot into Core-1 cache (O(1) lock-free SPSC).
    deps_.networkBridge.drainWorkerStatus(nowMs);

    // 2. Build read-only cross-component observation for FaultSupervisor.
    FaultObservationInput obs = buildObservation(gates, nowMs, false);

    // 3. Observe safety & jam state, then compute effective fail-closed sorter permission.
    (void)deps_.faultSupervisor.observeTick(obs, deps_.clock.bound() ? &deps_.clock : nullptr);
    effectivePermission_ = deps_.faultSupervisor.computeEffectiveSorterPermission(deps_.cloud, obs);
    if (disarmed_ || !gates.productionTimingGateClosed ||
        !gates.physicalCalibrationVerified || !gates.actualModelReady) {
        effectivePermission_.enabled = false;
        effectivePermission_.rehome = false;
    }

    // 4. Advance single sorting FSM (safe no-op while DISARMED / Uninitialized not begun).
    deps_.sorter.tick(nowMs);

    // 5. Sole consumer of OrangeSorter::takeOutcome() -> atomic counter + Serial CSV logger.
    const auto pipeRes = deps_.pipeline.poll(deps_.sorter);
    result.outcomeConsumed = pipeRes.consumedOutcome;

    // 6. STRICT 1:1 LOCKSTEP immediately after poll(): observe DisplaySyncView in BOTH
    //    FaultSupervisor (missed-snapshot detector) AND OfflineRecordQueue before any future poll().
    bool missedSnapshots = false;
    (void)deps_.faultSupervisor.observePipeline(deps_.pipeline, missedSnapshots);
    result.pipelineOrderingViolation = missedSnapshots ||
                                       deps_.faultSupervisor.snapshot().pipelineOrderingViolationDetected;

    // Refresh post-tick state fields BEFORE building liveStatus so OfflineRecordQueue & CloudClient
    // observe any state transition produced by deps_.sorter.tick() in this exact iteration (I-08).
    obs.sorterState = deps_.sorter.state();
    obs.acquisitionActive = deps_.acquisition.active();
    obs.hasPendingOutcome = deps_.pipeline.hasPendingLog();
    obs.gateReady = deps_.gate.isReady();
    obs.gateState = deps_.gate.state();
    obs.gateMoving = deps_.gate.isMoving();
    obs.guideReady = deps_.guide.isReady();
    obs.guideMoving = deps_.guide.isMoving();
    obs.guideAngleDeg = deps_.guide.currentAngleDeg();
    obs.health.serialBackpressureActive = obs.hasPendingOutcome;

    const auto liveStatus = deps_.faultSupervisor.buildLiveStatus(obs);
    (void)deps_.offlineQueue.stepSync(
        deps_.pipeline,
        deps_.netTime,
        deps_.cloud,
        liveStatus,
        deps_.clock.bound() ? &deps_.clock : nullptr
    );

    // 7. Bounded non-blocking network & cloud state machines (Core 1 -> Core 0 SPSC < 50 us).
    const bool allowNetIo = isNetworkAllowedState(deps_.sorter.state());
    if (networkConfigured_) {
        (void)deps_.netTime.tick(allowNetIo);
    }
    if (cloudConfigured_) {
        (void)deps_.cloud.tick(deps_.netTime.status(), liveStatus, allowNetIo);
    }

    // Recompute effective permission immediately after CloudClient::tick() so an incoming remote
    // V4=0 pause takes effect in the same tick with zero 1-tick lag (I-01).
    obs.remotePaused = deps_.cloud.isRemotePaused();
    effectivePermission_ = deps_.faultSupervisor.computeEffectiveSorterPermission(deps_.cloud, obs);
    if (disarmed_ || !gates.productionTimingGateClosed ||
        !gates.physicalCalibrationVerified || !gates.actualModelReady) {
        effectivePermission_.enabled = false;
        effectivePermission_.rehome = false;
    }

    // 8. Alt-O1 incremental 16-byte OLED flush (ZERO full blocking display.display() while armed;
    //    preempts cleanly with ZERO Wire traffic whenever sensorBusIdle == false).
    //    While strictly DISARMED and unstarted (Uninitialized), no rehoming or sensing is active,
    //    so quiescent incremental status/summary chunks are safe to step (armed Uninitialized stays blocked).
    const bool sensorBusIdle = !deps_.acquisition.active() && deps_.ultrasonicSampler.idle();
    const bool isOnline = deps_.cloud.status().blynkConnected;
    const SystemState oledGateState =
        (disarmed_ && deps_.sorter.state() == SystemState::Uninitialized)
            ? SystemState::Hold
            : deps_.sorter.state();
    if (deps_.display.isInitialized()) {
        if (deps_.faultSupervisor.hasLatchedFault()) {
            const auto fSnap = deps_.faultSupervisor.snapshot();
            const uint32_t dispFrameSeq = deps_.display.incrementalStats().frameSequence;
            if (!faultOledStaged_ || lastStagedFaultCode_ != fSnap.activeCode ||
                lastStagedFaultOnline_ != isOnline || lastStagedFaultFrameSeq_ != dispFrameSeq) {
                char title[kOledStatusLineCap]{};
                char detail[kOledStatusLineCap]{};
                if (deps_.faultSupervisor.formatOledStatus(title, detail, isOnline) &&
                    deps_.display.stageStatusFrame(title, detail, isOnline) == hardware::DisplayError::Ok) {
                    faultOledStaged_ = true;
                    lastStagedFaultCode_ = fSnap.activeCode;
                    lastStagedFaultOnline_ = isOnline;
                    lastStagedFaultFrameSeq_ = deps_.display.incrementalStats().frameSequence;
                }
            }
            const bool allowOled = SortingOutcomePipeline::canStepIncrementalDisplay(
                oledGateState, sensorBusIdle);
            (void)deps_.display.stepIncrementalFlush(
                allowOled,
                result.displayChunkSent,
                result.displayFrameCompleted,
                deps_.displayClock.nowUs != nullptr ? &deps_.displayClock : nullptr
            );
        } else {
            const bool leavingFaultScreen = faultOledStaged_;
            faultOledStaged_ = false;
            if (leavingFaultScreen) {
                // Force live summary/status re-staging so stale FAULT banner never persists after recovery (I-05).
                deps_.pipeline.invalidateDisplayStage();
            }
            if (deps_.pipeline.displayView().lastEvent.has_value()) {
                (void)deps_.pipeline.syncDisplayIncremental(
                    deps_.display,
                    oledGateState,
                    sensorBusIdle,
                    isOnline,
                    result.displayChunkSent,
                    result.displayFrameCompleted,
                    deps_.displayClock.nowUs != nullptr ? &deps_.displayClock : nullptr
                );
            } else {
                if (leavingFaultScreen) {
                    char title[kOledStatusLineCap]{};
                    char detail[kOledStatusLineCap]{};
                    if (deps_.faultSupervisor.formatOledStatus(title, detail, isOnline)) {
                        (void)deps_.display.stageStatusFrame(title, detail, isOnline);
                    }
                }
                if (deps_.display.hasPendingIncrementalFlush()) {
                    const bool allowOled = SortingOutcomePipeline::canStepIncrementalDisplay(
                        oledGateState, sensorBusIdle);
                    (void)deps_.display.stepIncrementalFlush(
                        allowOled,
                        result.displayChunkSent,
                        result.displayFrameCompleted,
                        deps_.displayClock.nowUs != nullptr ? &deps_.displayClock : nullptr
                    );
                }
            }
        }
    }

    const uint32_t elapsedUs = static_cast<uint32_t>(readUs(deps_.clock) - startedUs);
    lastTickDurationUs_ = elapsedUs;
    if (elapsedUs > maxTickDurationUs_) {
        maxTickDurationUs_ = elapsedUs;
    }
    ++tickCount_;
    result.elapsedUs = elapsedUs;
    return result;
}

ProductionAppStatus ProductionApplication::status(const ProductionReadinessGates& gates) const {
    ProductionAppStatus st{};
    const uint32_t nowMs = readMs(deps_.clock);
    const auto fSnap = deps_.faultSupervisor.snapshot();
    const auto netSnap = deps_.netTime.status();
    const auto cloudSnap = deps_.cloud.status();
    const auto queueSnap = deps_.offlineQueue.status();

    st.initialized = initialized_;
    st.disarmed = disarmed_;
    st.canAuthorizeSorting = initialized_ && !disarmed_ &&
                             gates.productionTimingGateClosed &&
                             gates.physicalCalibrationVerified &&
                             gates.actualModelReady &&
                             !fSnap.faultLatched &&
                             !deps_.cloud.isRemotePaused();
    st.networkConfigured = networkConfigured_;
    st.cloudConfigured = cloudConfigured_;
    st.sorterState = deps_.sorter.state();
    st.faultLatched = fSnap.faultLatched;
    st.activeFailureClass = fSnap.activeClass;
    st.activeFailureCode = fSnap.activeCode;
    st.pipelineOrderingViolation = fSnap.pipelineOrderingViolationDetected;
    st.missedPipelineSnapshots = fSnap.missedPipelineSnapshotCount;
    st.workerStalled = deps_.networkBridge.isWorkerStalled(nowMs, config_.workerStallTimeoutMs);
    st.wifiConnected = netSnap.wifiConnected;
    st.ntpSynchronized = netSnap.ntpSynchronized;
    st.blynkConnected = cloudSnap.blynkConnected;
    st.offlineQueueOccupancy = queueSnap.occupancy;
    st.counters = deps_.pipeline.countersSnapshot();
    st.displayStats = deps_.display.incrementalStats();
    st.bridgeDiagnostics = deps_.networkBridge.diagnostics();
    st.lastTickDurationUs = lastTickDurationUs_;
    st.maxTickDurationUs = maxTickDurationUs_;
    st.tickCount = tickCount_;
    return st;
}

}  // namespace orange_sorter::application
