#include "application/FaultSupervisor.hpp"

#include <cstring>
#include <limits>

namespace orange_sorter::application {
namespace {

constexpr uint32_t kHalfU32 = static_cast<uint32_t>(std::numeric_limits<int32_t>::max());

bool isValidSystemState(SystemState s) {
    return static_cast<uint8_t>(s) <= static_cast<uint8_t>(SystemState::Hold);
}

bool isValidGateState(hardware::GateState gs) {
    return static_cast<uint8_t>(gs) <= static_cast<uint8_t>(hardware::GateState::Held);
}

bool isTerminalState(SystemState s) {
    return s == SystemState::Fault || s == SystemState::Hold;
}

bool isRecoveryEligibleState(SystemState s) {
    return s == SystemState::Uninitialized ||
           s == SystemState::Hold ||
           s == SystemState::Fault;
}

bool isActiveSortingPhase(SystemState s) {
    return s == SystemState::FruitDetected ||
           s == SystemState::Measuring ||
           s == SystemState::Classifying ||
           s == SystemState::PositioningGuide ||
           s == SystemState::GuideSettling ||
           s == SystemState::ReleasingFruit ||
           s == SystemState::WaitingSettle ||
           s == SystemState::ClosingGate ||
           s == SystemState::WaitingClearance ||
           s == SystemState::ReturningGuide ||
           s == SystemState::LoggingAndReset;
}

bool isPreOpenFruitState(SystemState s) {
    return s == SystemState::FruitDetected ||
           s == SystemState::Measuring ||
           s == SystemState::Classifying ||
           s == SystemState::PositioningGuide ||
           s == SystemState::GuideSettling;
}

bool isMotionState(SystemState s) {
    return s == SystemState::Uninitialized ||
           s == SystemState::PositioningGuide ||
           s == SystemState::ReleasingFruit ||
           s == SystemState::ClosingGate ||
           s == SystemState::ReturningGuide;
}

// Rollover-safe monotonic elapsed check that rejects backward clock regression (d > kHalfU32).
bool elapsedReached(uint32_t nowMs, uint32_t sinceMs, uint32_t windowMs) {
    const uint32_t d = nowMs - sinceMs;
    return d <= kHalfU32 && d >= windowMs;
}

uint32_t safeElapsedMs(uint32_t nowMs, uint32_t sinceMs) {
    const uint32_t d = nowMs - sinceMs;
    return d <= kHalfU32 ? d : 0u;
}

bool isEmptyLive(const PresenceView& pv) {
    return pv.liveEvidence &&
           pv.state == PresenceState::Empty &&
           pv.lastEcho.has_value() &&
           *pv.lastEcho == PresenceEcho::EmptyRange;
}

bool isBadEcho(const PresenceView& pv) {
    if (!pv.lastEcho.has_value()) {
        return false;
    }
    const auto e = *pv.lastEcho;
    return e == PresenceEcho::Ambiguous ||
           e == PresenceEcho::Invalid ||
           e == PresenceEcho::Timeout ||
           e == PresenceEcho::Stale;
}

bool isGoodEcho(const PresenceView& pv) {
    if (!pv.lastEcho.has_value()) {
        return false;
    }
    const auto e = *pv.lastEcho;
    return e == PresenceEcho::FruitRange || e == PresenceEcho::EmptyRange;
}

// Every hardware/sensor/actuator/timing/interlock fault code that forbids Wire cleanup.
bool forbidsWireCleanupCode(FailureCode code) {
    return code == FailureCode::SensorInitFailed ||
           code == FailureCode::ColorSensorBusFault ||
           code == FailureCode::CleanupFailed ||
           code == FailureCode::UltrasonicEchoFault ||
           code == FailureCode::AmbiguousPresence ||
           code == FailureCode::ActuatorCommandFailed ||
           code == FailureCode::ActuatorRouteLost ||
           code == FailureCode::TimingOverrun ||
           code == FailureCode::InterlockViolation;
}

bool hasCalibrationError(const SubsystemHealthInput& h) {
    return !h.calibrationReady ||
           h.lastColorError == hardware::ColorSensorError::InvalidCalibration ||
           h.lastAcquisitionError == AcquisitionError::InvalidProfile ||
           h.lastAcquisitionError == AcquisitionError::ProfileNotAllowed ||
           h.lastAcquisitionError == AcquisitionError::InvalidBinding;
}

bool hasModelNotReadyError(const SubsystemHealthInput& h) {
    return !h.modelReady ||
           h.lastClassifierError == classification::ClassifierError::ModelNotReady;
}

void copyBounded21(char (&dst)[kOledStatusLineCap], const char* src) {
    if (!src) {
        dst[0] = '\0';
        return;
    }
    std::size_t i = 0u;
    while (i + 1u < kOledStatusLineCap && src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

struct CandidateClassification {
    FailureClass failureClass = FailureClass::None;
    FailureCode code = FailureCode::None;
    JamInferenceKind jam = JamInferenceKind::None;
    bool haltsLocalSorting = false;
    bool latchesFault = false;
    bool hardwareFault = false;
    bool genericSorterFault = false;
};

void considerCandidate(CandidateClassification& best, const CandidateClassification& cand) {
    if (static_cast<uint8_t>(cand.failureClass) > static_cast<uint8_t>(best.failureClass)) {
        best = cand;
    } else if (cand.failureClass == best.failureClass) {
        if (cand.hardwareFault && !best.hardwareFault) {
            best = cand;
        } else if (!cand.genericSorterFault && best.genericSorterFault) {
            best = cand;
        }
    }
}

}  // namespace

bool validateJamDetectionPolicy(const JamDetectionPolicy& policy) {
    if (policy.missingExitWindowMs == 0u || policy.missingExitWindowMs > kHalfU32) {
        return false;
    }
    if (policy.persistentPresenceWindowMs == 0u || policy.persistentPresenceWindowMs > kHalfU32) {
        return false;
    }
    if (policy.gateClosureObstructionWindowMs > kHalfU32) {
        return false;
    }
    if (policy.motionStagnationWindowMs == 0u || policy.motionStagnationWindowMs > kHalfU32) {
        return false;
    }
    if (policy.clearanceObstructionWindowMs == 0u || policy.clearanceObstructionWindowMs > kHalfU32) {
        return false;
    }
    if (policy.ambiguousEchoStreakLimit < kMinAmbiguousEchoStreakLimit ||
        policy.ambiguousEchoStreakLimit > kMaxAmbiguousEchoStreakLimit) {
        return false;
    }
    return true;
}

bool validateFaultSupervisorConfig(const FaultSupervisorConfig& config) {
    if (!validateJamDetectionPolicy(config.jamPolicy)) {
        return false;
    }
    if (config.maxTickDurationUs == 0u ||
        config.maxTickDurationUs > config::SystemConfig::kHealthyTickUs) {
        return false;
    }
    return true;
}

StateContainmentPlan evaluateStateContainment(
    SystemState state,
    FailureClass failureClass,
    FailureCode failureCode,
    hardware::GateState gateState,
    bool gateReady,
    bool guideReady,
    bool commandedOpen,
    bool /*chamberExit*/,
    bool holdAllowsWire
) {
    StateContainmentPlan plan{};
    plan.sourceState = isValidSystemState(state) ? state : SystemState::Fault;
    plan.unconditionalDetachBothForbidden = true;
    plan.allowAutoClearCycling = false;
    plan.allowS2Movement = false;
    plan.allowRelease = false;
    plan.softwareStopIsNotHardwareEstop = true;
    plan.powerLossSafetyNotGuaranteedByFirmware = true;

    const bool validGate = isValidGateState(gateState);
    const bool gateRouteLost =
        !validGate ||
        !gateReady ||
        gateState == hardware::GateState::Detached ||
        gateState == hardware::GateState::Fault;
    const bool guideRouteLost = !guideReady;

    const bool wireForbiddenCode = forbidsWireCleanupCode(failureCode);

    const bool midCloseOrHeld =
        plan.sourceState == SystemState::ClosingGate ||
        gateState == hardware::GateState::Closing ||
        gateState == hardware::GateState::Held;

    const bool releaseOpenPhase =
        plan.sourceState == SystemState::ReleasingFruit ||
        plan.sourceState == SystemState::WaitingSettle ||
        gateState == hardware::GateState::Open ||
        gateState == hardware::GateState::Opening ||
        (plan.sourceState == SystemState::Fault && commandedOpen &&
         gateState != hardware::GateState::Closed);

    if (gateRouteLost) {
        plan.gateS1Action = ActuatorContainmentAction::ReportRouteLost_ManualInspect;
    } else if (midCloseOrHeld) {
        // Never command blind closure when gate is Closing or halted mid-travel (GateState::Held).
        plan.gateS1Action = ActuatorContainmentAction::HoldCommand_AbortClose;
    } else if (releaseOpenPhase) {
        plan.gateS1Action = ActuatorContainmentAction::HoldOpen_DoNotAutoClose;
    } else if (plan.sourceState == SystemState::Hold && failureClass == FailureClass::None &&
               gateState == hardware::GateState::Closed) {
        plan.gateS1Action = ActuatorContainmentAction::HoldSafeOrDisarm;
    } else {
        plan.gateS1Action = ActuatorContainmentAction::HoldClosedCommand;
    }

    const bool gateNotConfirmedClosed =
        gateRouteLost ||
        gateState != hardware::GateState::Closed ||
        releaseOpenPhase ||
        midCloseOrHeld;

    if (guideRouteLost) {
        plan.guideS2Action = ActuatorContainmentAction::ReportRouteLost_ManualInspect;
    } else if (gateNotConfirmedClosed) {
        plan.guideS2Action = ActuatorContainmentAction::HoldTarget_InterlockLocked;
    } else if (plan.sourceState == SystemState::Hold && failureClass == FailureClass::None) {
        plan.guideS2Action = ActuatorContainmentAction::HoldSafeOrDisarm;
    } else {
        plan.guideS2Action = ActuatorContainmentAction::HoldCommand;
    }

    // Option A strict Wire cleanup contract: ONLY permitted in Measuring/Fault when holding
    // contract is validated, S1 is confirmed closed, both routes are ready, and no hardware/bus/
    // sensor/actuator/timing/interlock fault is active.
    plan.allowWireCleanup =
        holdAllowsWire &&
        (plan.sourceState == SystemState::Measuring || plan.sourceState == SystemState::Fault) &&
        gateState == hardware::GateState::Closed &&
        !wireForbiddenCode &&
        !gateRouteLost &&
        !guideRouteLost;

    plan.requiresManualInspection =
        gateRouteLost || guideRouteLost ||
        failureClass == FailureClass::SafetyFault ||
        failureClass == FailureClass::SuspectedObstruction ||
        failureCode == FailureCode::StartupChamberOccupied;

    plan.requiresExplicitRehome =
        failureClass == FailureClass::SafetyFault ||
        failureClass == FailureClass::SuspectedObstruction ||
        failureClass == FailureClass::RecoverableOperational ||
        failureClass == FailureClass::InvalidFruitOrMeasurement ||
        gateRouteLost || guideRouteLost;

    return plan;
}

const char* failureClassToString(FailureClass fc) {
    switch (fc) {
        case FailureClass::None: return "NONE";
        case FailureClass::CommunicationFailure: return "COMM";
        case FailureClass::RecoverableOperational: return "RECOVERABLE";
        case FailureClass::InvalidFruitOrMeasurement: return "INVALID_FRUIT";
        case FailureClass::SuspectedObstruction: return "SUSPECTED_JAM";
        case FailureClass::SafetyFault: return "SAFETY_FAULT";
        default: return "UNKNOWN";
    }
}

const char* failureCodeToString(FailureCode code) {
    switch (code) {
        case FailureCode::None: return "NONE";
        case FailureCode::SensorInitFailed: return "SENSOR_INIT";
        case FailureCode::ColorSensorBusFault: return "I2C_COLOR";
        case FailureCode::CleanupFailed: return "CLEANUP_FAIL";
        case FailureCode::UltrasonicEchoFault: return "ECHO_FAULT";
        case FailureCode::AmbiguousPresence: return "AMBIG_ECHO";
        case FailureCode::InvalidCalibration: return "BAD_CALIB";
        case FailureCode::InvalidMeasurement: return "BAD_MEAS";
        case FailureCode::ClassificationRejected: return "UNKNOWN_FRUIT";
        case FailureCode::ModelNotReady: return "MODEL_UNREADY";
        case FailureCode::ActuatorCommandFailed: return "ACTUATOR_FAIL";
        case FailureCode::ActuatorRouteLost: return "ROUTE_LOST";
        case FailureCode::TimingOverrun: return "TIMING_OVRN";
        case FailureCode::AcquisitionDeadlineExceeded: return "ACQ_DEADLINE";
        case FailureCode::MotionDeadlineStagnation: return "JAM_MOTION";
        case FailureCode::MissingConfirmedExitJam: return "JAM_NO_EXIT";
        case FailureCode::GateClosureObstructionJam: return "JAM_GATE_CLS";
        case FailureCode::PostExitClearanceObstructionJam: return "JAM_CLEARANCE";
        case FailureCode::PersistentChamberOccupancyJam: return "JAM_OCCUPIED";
        case FailureCode::GateClearanceLost: return "GATE_CLEAR";
        case FailureCode::DownstreamClearanceLost: return "DOWN_CLEAR";
        case FailureCode::UnexpectedChamberArrival: return "UNEXP_ARRIVE";
        case FailureCode::UnexpectedChamberEmpty: return "UNEXP_EMPTY";
        case FailureCode::StartupChamberOccupied: return "START_OCC";
        case FailureCode::InterlockViolation: return "INTERLOCK";
        case FailureCode::LocalStopRequested: return "LOCAL_STOP";
        case FailureCode::RemoteStopRequested: return "REMOTE_STOP";
        case FailureCode::NetworkUnavailable: return "NET_OFFLINE";
        case FailureCode::SerialOutputUnavailable: return "SERIAL_BUSY";
        case FailureCode::OfflineQueueOverflow: return "QUEUE_OVFL";
        default: return "UNKNOWN";
    }
}

const char* jamInferenceToString(JamInferenceKind jam) {
    switch (jam) {
        case JamInferenceKind::None: return "NONE";
        case JamInferenceKind::MissingConfirmedExit: return "MISSING_EXIT";
        case JamInferenceKind::PersistentChamberOccupancy: return "PERSIST_OCC";
        case JamInferenceKind::GateClosureObstruction: return "GATE_OBSTRUCT";
        case JamInferenceKind::MotionDeadlineStagnation: return "MOTION_STAGN";
        case JamInferenceKind::PostExitClearanceObstruction: return "POST_EXIT_CLR";
        default: return "UNKNOWN";
    }
}

void FaultSupervisor::reset() {
    config_ = {};
    snapshot_ = {};
    snapshot_.initialized = false;
    snapshot_.disarmed = true;
    initialized_ = false;
    timingOverrunLatched_ = false;
    faultStateAcknowledged_ = false;
    latchedFromGenericSorterFault_ = false;
    rehomeInProgress_ = false;
    lastObservedRemotePaused_ = false;
    hasStateClock_ = false;
    currentState_ = SystemState::Uninitialized;
    lastActiveNonTerminalState_ = SystemState::Uninitialized;
    stateEnteredAtMs_ = 0u;
    missingExitClockActive_ = false;
    missingExitSinceMs_ = 0u;
    waitingSettleExitObserved_ = false;
    persistentPresenceClockActive_ = false;
    persistentPresenceSinceMs_ = 0u;
    gateClosureClockActive_ = false;
    gateClosureSinceMs_ = 0u;
    clearanceClockActive_ = false;
    clearanceSinceMs_ = 0u;
    motionClockActive_ = false;
    motionSinceMs_ = 0u;
    lastPresencePingId_ = 0u;
    hasLastActivePresence_ = false;
    lastActivePresence_ = {};
    lastActiveGatePathClear_ = true;
    lastActiveDownstreamClear_ = true;
    lastActiveCommandedOpen_ = false;
    lastActiveChamberExit_ = false;
    hasObservedPipelineSnapshot_ = false;
    lastObservedSnapshotVersion_ = 0u;
    hasObservedOutcomeCycle_ = false;
    lastObservedOutcomeCycleId_ = 0u;
    oledDirty_ = false;
    lastOledSyncedOnline_.reset();
}

void FaultSupervisor::resetSession() {
    const bool wasInit = initialized_;
    const FaultSupervisorConfig savedCfg = config_;
    reset();
    if (wasInit) {
        config_ = savedCfg;
        initialized_ = true;
        snapshot_.initialized = true;
        snapshot_.disarmed = true;
        oledDirty_ = true;
    }
}

FaultSupervisorError FaultSupervisor::begin(const FaultSupervisorConfig& config) {
    reset();
    if (!validateFaultSupervisorConfig(config)) {
        return FaultSupervisorError::InvalidConfig;
    }
    config_ = config;
    initialized_ = true;
    snapshot_.initialized = true;
    snapshot_.disarmed = true;
    snapshot_.observability = BomObservabilityLimits{};
    snapshot_.containment = evaluateStateContainment(
        SystemState::Uninitialized, FailureClass::None, FailureCode::None,
        hardware::GateState::Detached, false, false, false, false, false);
    oledDirty_ = true;
    return FaultSupervisorError::Ok;
}

FaultStepResult FaultSupervisor::observeTick(
    const FaultObservationInput& input,
    const cloud::MonotonicClockPort* optionalClock
) {
    FaultStepResult res{};
    if (!initialized_) {
        res.error = FaultSupervisorError::NotInitialized;
        return res;
    }

    const bool hasClock = (optionalClock != nullptr && optionalClock->bound());
    const uint32_t startedUs = hasClock ? optionalClock->nowUs(optionalClock->context) : 0u;

    const bool prevDisarmed = snapshot_.disarmed;
    const bool prevQueueOverflow = snapshot_.offlineQueueOverflow;
    const bool prevSerialBackpressure = snapshot_.serialBackpressureActive;
    const FailureClass prevClass = snapshot_.activeClass;
    const FailureCode prevCode = snapshot_.activeCode;
    const bool wasLatched = snapshot_.faultLatched;
    const bool wasInferredJam = snapshot_.inferredJam;

    const bool inputStateValid = isValidSystemState(input.sorterState);
    const SystemState state = inputStateValid ? input.sorterState : SystemState::Fault;

    // Enforce disarmed invariant whenever timing gate is open or caller reports disarmed.
    if (!input.health.productionArmed || !input.health.productionTimingGateClosed) {
        snapshot_.disarmed = true;
        rehomeInProgress_ = false;
    }

    // Track single-shot rehome lifecycle: once OrangeSorter leaves Uninitialized, consume token.
    if (rehomeInProgress_ && state != SystemState::Uninitialized) {
        rehomeInProgress_ = false;
    }

    // Clear fault-state acknowledgement once OrangeSorter exits Fault (e.g. rehoming started).
    if (state != SystemState::Fault) {
        faultStateAcknowledged_ = false;
    }

    // Track monotonic dwell in current state (rollover-safe & regression-safe).
    if (!hasStateClock_ || state != currentState_) {
        hasStateClock_ = true;
        currentState_ = state;
        stateEnteredAtMs_ = input.nowMs;
        gateClosureClockActive_ = false;
        clearanceClockActive_ = false;
        motionClockActive_ = false;
        if (state != SystemState::ReleasingFruit && state != SystemState::WaitingSettle) {
            missingExitClockActive_ = false;
            waitingSettleExitObserved_ = false;
        }
    }
    const uint32_t stateDwellMs = safeElapsedMs(input.nowMs, stateEnteredAtMs_);
    snapshot_.currentStateDwellMs = stateDwellMs;

    if (!isTerminalState(state)) {
        lastActiveNonTerminalState_ = state;
        hasLastActivePresence_ = true;
        lastActivePresence_ = input.presence;
        lastActiveGatePathClear_ = input.health.gatePathClear;
        lastActiveDownstreamClear_ = input.health.downstreamClear;
        if (state == SystemState::Idle || state == SystemState::Uninitialized) {
            lastActiveCommandedOpen_ = false;
            lastActiveChamberExit_ = false;
        } else if (state == SystemState::ReleasingFruit || state == SystemState::WaitingSettle) {
            if (input.gateState == hardware::GateState::Open || input.gateState == hardware::GateState::Opening) {
                lastActiveCommandedOpen_ = true;
            }
        } else if (state == SystemState::ClosingGate || state == SystemState::WaitingClearance ||
                   state == SystemState::ReturningGuide || state == SystemState::LoggingAndReset) {
            lastActiveCommandedOpen_ = true;
            lastActiveChamberExit_ = true;
        }
    }

    lastObservedRemotePaused_ = input.remotePaused;

    // Record raw observations strictly separated from inferred jam diagnostics.
    snapshot_.lastObservedPresence = input.presence.state;
    snapshot_.lastObservedEcho = input.presence.lastEcho;
    snapshot_.lastObservedGateState = input.gateState;
    snapshot_.lastObservedGateReady = input.gateReady;
    snapshot_.lastObservedGuideReady = input.guideReady;
    snapshot_.lastObservedGuideAngleDeg = input.guideAngleDeg;
    snapshot_.physicalBinArrivalConfirmed = false;

    // C-02: Count bad ultrasonic echoes strictly per distinct ping (NOT per 4 ms tick!).
    const bool newPresenceSample =
        (input.presencePingId != 0u && input.presencePingId != lastPresencePingId_) ||
        input.presenceSampleUpdated;
    if (newPresenceSample) {
        if (input.presencePingId != 0u) {
            lastPresencePingId_ = input.presencePingId;
        }
        if (isBadEcho(input.presence)) {
            if (snapshot_.consecutiveBadEchoCount < 255u) {
                ++snapshot_.consecutiveBadEchoCount;
            }
        } else if (isGoodEcho(input.presence)) {
            snapshot_.consecutiveBadEchoCount = 0u;
        }
    } else if (input.presence.liveEvidence && isGoodEcho(input.presence)) {
        snapshot_.consecutiveBadEchoCount = 0u;
    }

    // Update non-halting communication & auxiliary degradation flags.
    snapshot_.networkUnavailable =
        !input.health.wifiConnected ||
        !input.health.blynkConnected ||
        input.health.lastBlynkFailure != cloud::BlynkFailureReason::None;
    snapshot_.serialBackpressureActive =
        input.health.serialBackpressureActive ||
        input.health.lastSerialLogError != EventLogError::Ok;
    snapshot_.offlineQueueOverflow = input.health.offlineQueueOverflow;
    snapshot_.communicationDegraded =
        snapshot_.networkUnavailable ||
        snapshot_.serialBackpressureActive ||
        snapshot_.offlineQueueOverflow;

    // I-01: Track bounded missing-exit timer only after S1 is Open and BEFORE live empty exit is observed.
    const bool openReleasePhase =
        (state == SystemState::WaitingSettle || state == SystemState::ReleasingFruit) &&
        input.gateState == hardware::GateState::Open;
    if (openReleasePhase) {
        if (isEmptyLive(input.presence)) {
            waitingSettleExitObserved_ = true;
            missingExitClockActive_ = false;
        } else if (!waitingSettleExitObserved_) {
            if (!missingExitClockActive_) {
                missingExitClockActive_ = true;
                missingExitSinceMs_ = input.nowMs;
            }
        }
    } else {
        missingExitClockActive_ = false;
    }

    // Track remaining bounded jam dwell timers.
    const bool persistentOccPhase =
        state == SystemState::Uninitialized ||
        state == SystemState::Idle ||
        state == SystemState::FruitDetected;
    if (persistentOccPhase && input.presence.state == PresenceState::Occupied && input.presence.liveEvidence) {
        if (!persistentPresenceClockActive_) {
            persistentPresenceClockActive_ = true;
            persistentPresenceSinceMs_ = input.nowMs;
        }
    } else {
        persistentPresenceClockActive_ = false;
    }

    if (state == SystemState::ClosingGate && (!isEmptyLive(input.presence) || !input.health.gatePathClear)) {
        if (!gateClosureClockActive_) {
            gateClosureClockActive_ = true;
            gateClosureSinceMs_ = input.nowMs;
        }
    } else {
        gateClosureClockActive_ = false;
    }

    if (state == SystemState::WaitingClearance && (!isEmptyLive(input.presence) || !input.health.downstreamClear)) {
        if (!clearanceClockActive_) {
            clearanceClockActive_ = true;
            clearanceSinceMs_ = input.nowMs;
        }
    } else {
        clearanceClockActive_ = false;
    }

    if (isMotionState(state) && (input.gateMoving || input.guideMoving)) {
        if (!motionClockActive_) {
            motionClockActive_ = true;
            motionSinceMs_ = input.nowMs;
        }
    } else {
        motionClockActive_ = false;
    }

    // Evaluate ALL candidate failures with strict priority ordering.
    CandidateClassification best{};

    // --- Priority 5: SafetyFault ---
    if (!inputStateValid) {
        considerCandidate(best, {FailureClass::SafetyFault, FailureCode::InterlockViolation,
                                 JamInferenceKind::None, true, true, true, false});
    }
    if (input.health.hardwareFaultPinActive || input.health.guideFaultActive) {
        considerCandidate(best, {FailureClass::SafetyFault, FailureCode::ActuatorCommandFailed,
                                 JamInferenceKind::None, true, true, true, false});
    }
    if (input.health.timingOverrunObserved ||
        input.health.lastAcquisitionError == AcquisitionError::TimingViolation) {
        timingOverrunLatched_ = true;
        considerCandidate(best, {FailureClass::SafetyFault, FailureCode::TimingOverrun,
                                 JamInferenceKind::None, true, true, true, false});
    }
    if (input.health.cleanupFailed) {
        considerCandidate(best, {FailureClass::SafetyFault, FailureCode::CleanupFailed,
                                 JamInferenceKind::None, true, true, true, false});
    }
    if (!input.health.colorSensorReady ||
        input.health.lastColorError == hardware::ColorSensorError::NotInitialized ||
        input.health.lastColorError == hardware::ColorSensorError::DeviceNotFound ||
        !input.health.sizeSensorReady ||
        input.health.lastSizeError == hardware::SizeSensorError::NotInitialized) {
        considerCandidate(best, {FailureClass::SafetyFault, FailureCode::SensorInitFailed,
                                 JamInferenceKind::None, true, true, true, false});
    }
    if (input.health.lastColorError == hardware::ColorSensorError::ReadFailed ||
        input.health.lastAcquisitionError == AcquisitionError::ColorReadFailed) {
        considerCandidate(best, {FailureClass::SafetyFault, FailureCode::ColorSensorBusFault,
                                 JamInferenceKind::None, true, true, true, false});
    }
    if (input.health.lastAcquisitionError == AcquisitionError::InterlockLost) {
        considerCandidate(best, {FailureClass::SafetyFault, FailureCode::InterlockViolation,
                                 JamInferenceKind::None, true, true, true, false});
    }
    if (input.health.lastAcquisitionError == AcquisitionError::SizeReadFailed ||
        (input.health.lastSizeError == hardware::SizeSensorError::EchoTimeout &&
         state == SystemState::Measuring)) {
        considerCandidate(best, {FailureClass::SafetyFault, FailureCode::UltrasonicEchoFault,
                                 JamInferenceKind::None, true, true, true, false});
    }
    if (!isValidGateState(input.gateState) || input.gateState == hardware::GateState::Fault) {
        considerCandidate(best, {FailureClass::SafetyFault, FailureCode::ActuatorCommandFailed,
                                 JamInferenceKind::None, true, true, true, false});
    }
    if ((!input.gateReady || !input.guideReady) &&
        state != SystemState::Uninitialized && state != SystemState::Hold && state != SystemState::Fault) {
        considerCandidate(best, {FailureClass::SafetyFault, FailureCode::ActuatorRouteLost,
                                 JamInferenceKind::None, true, true, true, false});
    }
    if (snapshot_.consecutiveBadEchoCount >= config_.jamPolicy.ambiguousEchoStreakLimit) {
        considerCandidate(best, {FailureClass::SafetyFault, FailureCode::AmbiguousPresence,
                                 JamInferenceKind::None, true, true, true, false});
    }
    if (input.health.lastAcquisitionError == AcquisitionError::DeadlineExceeded) {
        considerCandidate(best, {FailureClass::SafetyFault, FailureCode::AcquisitionDeadlineExceeded,
                                 JamInferenceKind::None, true, true, false, false});
    }
    if (hasCalibrationError(input.health) &&
        (isActiveSortingPhase(state) || state == SystemState::Idle)) {
        considerCandidate(best, {FailureClass::SafetyFault, FailureCode::InvalidCalibration,
                                 JamInferenceKind::None, true, true, false, false});
    }
    if (!input.health.gatePathClear &&
        (state == SystemState::GuideSettling || state == SystemState::ReleasingFruit ||
         state == SystemState::WaitingSettle)) {
        considerCandidate(best, {FailureClass::SafetyFault, FailureCode::GateClearanceLost,
                                 JamInferenceKind::None, true, true, false, false});
    }
    if (!input.health.downstreamClear &&
        (state == SystemState::Classifying || state == SystemState::PositioningGuide ||
         state == SystemState::ReturningGuide || state == SystemState::LoggingAndReset)) {
        considerCandidate(best, {FailureClass::SafetyFault, FailureCode::DownstreamClearanceLost,
                                 JamInferenceKind::None, true, true, false, false});
    }

    // --- Priority 4: SuspectedObstruction (Inferred Jam from locked BOM only, regression-safe I-02) ---
    if (missingExitClockActive_ &&
        elapsedReached(input.nowMs, missingExitSinceMs_, config_.jamPolicy.missingExitWindowMs)) {
        considerCandidate(best, {FailureClass::SuspectedObstruction, FailureCode::MissingConfirmedExitJam,
                                 JamInferenceKind::MissingConfirmedExit, true, true, false, false});
    }
    if (gateClosureClockActive_ &&
        elapsedReached(input.nowMs, gateClosureSinceMs_, config_.jamPolicy.gateClosureObstructionWindowMs)) {
        considerCandidate(best, {FailureClass::SuspectedObstruction, FailureCode::GateClosureObstructionJam,
                                 JamInferenceKind::GateClosureObstruction, true, true, false, false});
    }
    if ((state == SystemState::ReturningGuide || state == SystemState::LoggingAndReset) &&
        input.presence.state == PresenceState::Occupied && input.presence.liveEvidence) {
        considerCandidate(best, {FailureClass::SuspectedObstruction, FailureCode::UnexpectedChamberArrival,
                                 JamInferenceKind::None, true, true, false, false});
    }
    if (clearanceClockActive_ &&
        elapsedReached(input.nowMs, clearanceSinceMs_, config_.jamPolicy.clearanceObstructionWindowMs)) {
        considerCandidate(best, {FailureClass::SuspectedObstruction, FailureCode::PostExitClearanceObstructionJam,
                                 JamInferenceKind::PostExitClearanceObstruction, true, true, false, false});
    }
    if (motionClockActive_ &&
        elapsedReached(input.nowMs, motionSinceMs_, config_.jamPolicy.motionStagnationWindowMs)) {
        considerCandidate(best, {FailureClass::SuspectedObstruction, FailureCode::MotionDeadlineStagnation,
                                 JamInferenceKind::MotionDeadlineStagnation, true, true, false, false});
    }
    if (persistentPresenceClockActive_ &&
        elapsedReached(input.nowMs, persistentPresenceSinceMs_, config_.jamPolicy.persistentPresenceWindowMs)) {
        considerCandidate(best, {FailureClass::SuspectedObstruction, FailureCode::PersistentChamberOccupancyJam,
                                 JamInferenceKind::PersistentChamberOccupancy, true, true, false, false});
    }

    // C-01: Autonomous OrangeSorter Fault state (e.g. rehome fault with cycleId=0 or outcome
    // delayed by Serial backpressure) MUST latch fail-closed when no more specific fault/jam matched.
    if (inputStateValid && state == SystemState::Fault && !faultStateAcknowledged_ &&
        !snapshot_.faultLatched && !best.latchesFault) {
        considerCandidate(best, {FailureClass::SafetyFault, FailureCode::InterlockViolation,
                                 JamInferenceKind::None, true, true, false, true});
    }

    // --- Priority 3: InvalidFruitOrMeasurement ---
    if (hasModelNotReadyError(input.health)) {
        const bool latchDuringOp = isActiveSortingPhase(state);
        considerCandidate(best, {FailureClass::InvalidFruitOrMeasurement, FailureCode::ModelNotReady,
                                 JamInferenceKind::None, true, latchDuringOp, false, false});
    }
    if (input.health.lastAcquisitionError == AcquisitionError::InvalidColor ||
        input.health.lastAcquisitionError == AcquisitionError::InvalidSize ||
        input.health.lastAcquisitionError == AcquisitionError::ColorCalibrationFailed ||
        input.health.lastAcquisitionError == AcquisitionError::TimestampMismatch ||
        input.health.lastColorError == hardware::ColorSensorError::Saturated) {
        considerCandidate(best, {FailureClass::InvalidFruitOrMeasurement, FailureCode::InvalidMeasurement,
                                 JamInferenceKind::None, false, false, false, false});
    }
    if (input.health.lastClassifierError == classification::ClassifierError::InvalidInput ||
        input.health.lastClassifierError == classification::ClassifierError::OutOfDomain) {
        considerCandidate(best, {FailureClass::InvalidFruitOrMeasurement, FailureCode::ClassificationRejected,
                                 JamInferenceKind::None, false, false, false, false});
    }
    if (input.presence.unexpectedEmpty && isPreOpenFruitState(state)) {
        considerCandidate(best, {FailureClass::InvalidFruitOrMeasurement, FailureCode::UnexpectedChamberEmpty,
                                 JamInferenceKind::None, false, false, false, false});
    }

    // --- Priority 2: RecoverableOperational ---
    if (input.health.localStopRequested) {
        considerCandidate(best, {FailureClass::RecoverableOperational, FailureCode::LocalStopRequested,
                                 JamInferenceKind::None, true, false, false, false});
    } else if (input.remotePaused) {
        considerCandidate(best, {FailureClass::RecoverableOperational, FailureCode::RemoteStopRequested,
                                 JamInferenceKind::None, true, false, false, false});
    }

    // --- Priority 1: CommunicationFailure (NEVER halts local sorting, NEVER latches fault!) ---
    if (input.health.offlineQueueOverflow) {
        considerCandidate(best, {FailureClass::CommunicationFailure, FailureCode::OfflineQueueOverflow,
                                 JamInferenceKind::None, false, false, false, false});
    } else if (snapshot_.serialBackpressureActive) {
        considerCandidate(best, {FailureClass::CommunicationFailure, FailureCode::SerialOutputUnavailable,
                                 JamInferenceKind::None, false, false, false, false});
    } else if (snapshot_.networkUnavailable) {
        considerCandidate(best, {FailureClass::CommunicationFailure, FailureCode::NetworkUnavailable,
                                 JamInferenceKind::None, false, false, false, false});
    }

    // Apply latching & strict priority upgrade rules.
    if (best.latchesFault) {
        const bool shouldUpgrade =
            !snapshot_.faultLatched ||
            (latchedFromGenericSorterFault_ && !best.genericSorterFault) ||
            static_cast<uint8_t>(best.failureClass) > static_cast<uint8_t>(snapshot_.activeClass) ||
            (best.hardwareFault && !snapshot_.hardwareFaultLatched);

        if (!snapshot_.faultLatched) {
            snapshot_.faultLatched = true;
            snapshot_.rehomeAuthorizedForNextBegin = false;
            rehomeInProgress_ = false;
            snapshot_.faultSourceState = isTerminalState(state) ? lastActiveNonTerminalState_ : state;
            ++snapshot_.faultLatchCount;
            res.newlyLatchedFault = true;
            latchedFromGenericSorterFault_ = best.genericSorterFault;
        } else if (latchedFromGenericSorterFault_ && !best.genericSorterFault) {
            latchedFromGenericSorterFault_ = false;
        }
        if (shouldUpgrade) {
            snapshot_.activeClass = best.failureClass;
            snapshot_.activeCode = best.code;
            if (best.jam != JamInferenceKind::None) {
                snapshot_.activeJam = best.jam;
                snapshot_.inferredJam = true;
            } else {
                snapshot_.activeJam = JamInferenceKind::None;
                snapshot_.inferredJam = false;
            }
        }
        if (best.hardwareFault) {
            snapshot_.hardwareFaultLatched = true;
        }
        snapshot_.haltsLocalSorting = true;
    } else if (!snapshot_.faultLatched) {
        const bool preserveHoldReason =
            (state == SystemState::Hold) &&
            (snapshot_.activeClass == FailureClass::InvalidFruitOrMeasurement ||
             snapshot_.activeClass == FailureClass::RecoverableOperational) &&
            static_cast<uint8_t>(best.failureClass) < static_cast<uint8_t>(snapshot_.activeClass);
        if (!preserveHoldReason) {
            snapshot_.activeClass = best.failureClass;
            snapshot_.activeCode = best.code;
            snapshot_.activeJam = JamInferenceKind::None;
            snapshot_.inferredJam = false;
            snapshot_.haltsLocalSorting = best.haltsLocalSorting;
        }
        if (best.haltsLocalSorting) {
            snapshot_.rehomeAuthorizedForNextBegin = false;
            rehomeInProgress_ = false;
        }
    } else {
        // Fault remains latched even if transient input clears or WiFi/Blynk reconnects!
        snapshot_.haltsLocalSorting = true;
        snapshot_.rehomeAuthorizedForNextBegin = false;
        rehomeInProgress_ = false;
    }

    // Measure Option A strict healthy tick budget (<= 4,000 us; NEVER claims 8,000 us fault allowance).
    if (hasClock) {
        const uint32_t elapsedUs = optionalClock->nowUs(optionalClock->context) - startedUs;
        snapshot_.lastTickDurationUs = elapsedUs;
        res.elapsedUs = elapsedUs;
        if (elapsedUs > config_.maxTickDurationUs) {
            snapshot_.lastTickOverrun = true;
            ++snapshot_.timingOverrunCount;
            timingOverrunLatched_ = true;
            res.timingOverrun = true;
            res.error = FaultSupervisorError::TimingOverrun;
            if (!snapshot_.faultLatched) {
                snapshot_.faultLatched = true;
                snapshot_.faultSourceState = isTerminalState(state) ? lastActiveNonTerminalState_ : state;
                ++snapshot_.faultLatchCount;
                res.newlyLatchedFault = true;
            }
            latchedFromGenericSorterFault_ = false;
            snapshot_.hardwareFaultLatched = true;
            snapshot_.rehomeAuthorizedForNextBegin = false;
            rehomeInProgress_ = false;
            snapshot_.haltsLocalSorting = true;
            snapshot_.activeClass = FailureClass::SafetyFault;
            snapshot_.activeCode = FailureCode::TimingOverrun;
            snapshot_.activeJam = JamInferenceKind::None;
            snapshot_.inferredJam = false;
        } else {
            snapshot_.lastTickOverrun = false;
        }
    }

    // M-02: Account inferredJamCount strictly AFTER Option A timing check so overrun override
    // never leaves a stale newlyInferredJam or inflated inferredJamCount.
    if (snapshot_.inferredJam && !wasInferredJam) {
        ++snapshot_.inferredJamCount;
        res.newlyInferredJam = true;
    }

    // Compute state-specific containment plan (never unconditional detach, never auto clear cycling).
    snapshot_.containment = evaluateStateContainment(
        state,
        snapshot_.activeClass,
        snapshot_.activeCode,
        input.gateState,
        input.gateReady,
        input.guideReady,
        lastActiveCommandedOpen_ || input.gateState == hardware::GateState::Open,
        lastActiveChamberExit_,
        input.measurementHoldAllowsWire
    );
    // I-03 defense-in-depth: never allow Wire cleanup while any hardwareFault is latched.
    if (snapshot_.hardwareFaultLatched) {
        snapshot_.containment.allowWireCleanup = false;
    }

    // M-01: Dirty OLED on any visible status change including disarmed/queue/serial transitions.
    if (snapshot_.activeClass != prevClass ||
        snapshot_.activeCode != prevCode ||
        snapshot_.faultLatched != wasLatched ||
        snapshot_.disarmed != prevDisarmed ||
        snapshot_.offlineQueueOverflow != prevQueueOverflow ||
        snapshot_.serialBackpressureActive != prevSerialBackpressure) {
        oledDirty_ = true;
    }

    res.activeClass = snapshot_.activeClass;
    res.activeCode = snapshot_.activeCode;
    res.containment = snapshot_.containment;
    return res;
}

bool FaultSupervisor::observePipeline(const SortingOutcomePipeline& pipeline, bool& outMissedSnapshots) {
    outMissedSnapshots = false;
    if (!initialized_) {
        return false;
    }
    const auto view = pipeline.displayView();
    // I-06: Distinguish reset/empty pipeline via !lastEvent instead of snapshotVersion == 0u
    // so uint32_t wraparound UINT32_MAX -> 0u with a real event is never dropped.
    if (!view.lastEvent.has_value()) {
        hasObservedPipelineSnapshot_ = false;
        lastObservedSnapshotVersion_ = 0u;
        return false;
    }
    if (hasObservedPipelineSnapshot_ && view.snapshotVersion == lastObservedSnapshotVersion_) {
        return false;
    }
    const uint32_t delta = hasObservedPipelineSnapshot_
        ? (view.snapshotVersion - lastObservedSnapshotVersion_)
        : view.snapshotVersion;
    if (delta > 1u && delta <= kHalfU32) {
        outMissedSnapshots = true;
        snapshot_.missedPipelineSnapshotCount += (delta - 1u);
        snapshot_.pipelineOrderingViolationDetected = true;
    }
    hasObservedPipelineSnapshot_ = true;
    lastObservedSnapshotVersion_ = view.snapshotVersion;
    observeOutcomeRecord(*view.lastEvent);
    return true;
}

void FaultSupervisor::observeOutcomeRecord(const SortingEventRecord& event) {
    if (!initialized_) {
        return;
    }
    if (validateEventRecord(event) != EventLogError::Ok) {
        return;
    }
    // C-04: Fail-closed Stage 12/15 check — Rejected holds S1 closed and must never assert open/exit.
    if (event.disposition == CycleDisposition::Rejected &&
        (event.openAccepted || event.commandedOpen || event.chamberExit)) {
        return;
    }
    // C-04: Modular rollover-safe duplicate/stale sequenceId rejection.
    const uint32_t cid = event.record.sequenceId;
    if (hasObservedOutcomeCycle_) {
        const uint32_t delta = cid - lastObservedOutcomeCycleId_;
        if (delta == 0u || delta > kHalfU32) {
            return;
        }
    }
    hasObservedOutcomeCycle_ = true;
    lastObservedOutcomeCycleId_ = cid;

    snapshot_.hasObservedOutcome = true;
    snapshot_.lastObservedOutcomeCycleId = cid;
    snapshot_.lastOutcomeDisposition = event.disposition;
    snapshot_.lastOutcomeReason = event.reason;
    snapshot_.lastOutcomeCommandedOpen = event.commandedOpen;
    snapshot_.lastOutcomeChamberExit = event.chamberExit;
    snapshot_.lastOutcomeFaultAfterExit =
        (event.disposition == CycleDisposition::Fault && event.chamberExit);
    snapshot_.physicalBinArrivalConfirmed = false;

    if (snapshot_.lastOutcomeFaultAfterExit) {
        ++snapshot_.faultAfterExitCount;
    }

    if (event.disposition == CycleDisposition::Success) {
        if (!snapshot_.faultLatched && !snapshot_.communicationDegraded) {
            snapshot_.activeClass = FailureClass::None;
            snapshot_.activeCode = FailureCode::None;
            snapshot_.activeJam = JamInferenceKind::None;
            snapshot_.inferredJam = false;
            snapshot_.haltsLocalSorting = false;
        }
        oledDirty_ = true;
        return;
    }

    if (event.disposition == CycleDisposition::Rejected) {
        ++snapshot_.rejectionCount;
        if (!snapshot_.faultLatched) {
            switch (event.reason) {
                case CycleReason::Classification:
                    snapshot_.activeClass = FailureClass::InvalidFruitOrMeasurement;
                    snapshot_.activeCode = FailureCode::ClassificationRejected;
                    break;
                case CycleReason::StartupOccupied:
                    snapshot_.activeClass = FailureClass::RecoverableOperational;
                    snapshot_.activeCode = FailureCode::StartupChamberOccupied;
                    break;
                case CycleReason::Presence:
                    snapshot_.activeClass = FailureClass::InvalidFruitOrMeasurement;
                    snapshot_.activeCode = FailureCode::UnexpectedChamberEmpty;
                    break;
                case CycleReason::Interlock:
                    snapshot_.activeClass = FailureClass::RecoverableOperational;
                    snapshot_.activeCode = FailureCode::InterlockViolation;
                    break;
                default:
                    snapshot_.activeClass = FailureClass::InvalidFruitOrMeasurement;
                    snapshot_.activeCode = FailureCode::InvalidMeasurement;
                    break;
            }
            snapshot_.activeJam = JamInferenceKind::None;
            snapshot_.inferredJam = false;
        }
        oledDirty_ = true;
        return;
    }

    // CycleDisposition::Fault: correlate outcome reason with last active FSM phase if not yet
    // latched, OR refine a generic C-01 SystemState::Fault latch without double-counting faultLatchCount.
    if (!snapshot_.faultLatched || latchedFromGenericSorterFault_) {
        FailureClass fc = FailureClass::SafetyFault;
        FailureCode code = FailureCode::InterlockViolation;
        JamInferenceKind jam = JamInferenceKind::None;
        bool hw = false;

        switch (event.reason) {
            case CycleReason::Timeout:
                if (lastActiveNonTerminalState_ == SystemState::WaitingSettle && !event.chamberExit) {
                    fc = FailureClass::SuspectedObstruction;
                    code = FailureCode::MissingConfirmedExitJam;
                    jam = JamInferenceKind::MissingConfirmedExit;
                } else if (lastActiveNonTerminalState_ == SystemState::ClosingGate) {
                    fc = FailureClass::SuspectedObstruction;
                    code = FailureCode::GateClosureObstructionJam;
                    jam = JamInferenceKind::GateClosureObstruction;
                } else if (lastActiveNonTerminalState_ == SystemState::WaitingClearance) {
                    fc = FailureClass::SuspectedObstruction;
                    code = FailureCode::PostExitClearanceObstructionJam;
                    jam = JamInferenceKind::PostExitClearanceObstruction;
                } else if (lastActiveNonTerminalState_ == SystemState::Measuring) {
                    fc = FailureClass::SafetyFault;
                    code = FailureCode::AcquisitionDeadlineExceeded;
                } else if (isMotionState(lastActiveNonTerminalState_)) {
                    fc = FailureClass::SuspectedObstruction;
                    code = FailureCode::MotionDeadlineStagnation;
                    jam = JamInferenceKind::MotionDeadlineStagnation;
                } else {
                    fc = FailureClass::SafetyFault;
                    code = FailureCode::AcquisitionDeadlineExceeded;
                }
                break;
            case CycleReason::Interlock:
                if (lastActiveNonTerminalState_ == SystemState::ClosingGate &&
                    (!lastActiveGatePathClear_ ||
                     (hasLastActivePresence_ && !isEmptyLive(lastActivePresence_)))) {
                    fc = FailureClass::SuspectedObstruction;
                    code = FailureCode::GateClosureObstructionJam;
                    jam = JamInferenceKind::GateClosureObstruction;
                } else {
                    fc = FailureClass::SafetyFault;
                    code = FailureCode::InterlockViolation;
                }
                break;
            case CycleReason::Actuator:
                fc = FailureClass::SafetyFault;
                code = FailureCode::ActuatorCommandFailed;
                hw = true;
                break;
            case CycleReason::Sensor:
                fc = FailureClass::SafetyFault;
                code = FailureCode::ColorSensorBusFault;
                hw = true;
                break;
            case CycleReason::Timing:
                fc = FailureClass::SafetyFault;
                code = FailureCode::TimingOverrun;
                timingOverrunLatched_ = true;
                hw = true;
                break;
            case CycleReason::Presence:
                fc = FailureClass::SuspectedObstruction;
                code = FailureCode::UnexpectedChamberArrival;
                break;
            case CycleReason::Stop:
                fc = FailureClass::RecoverableOperational;
                code = lastObservedRemotePaused_ ? FailureCode::RemoteStopRequested
                                                 : FailureCode::LocalStopRequested;
                break;
            default:
                fc = FailureClass::SafetyFault;
                code = FailureCode::InterlockViolation;
                break;
        }

        const bool wasAlreadyLatched = snapshot_.faultLatched;
        const bool wasAlreadyJam = snapshot_.inferredJam;
        if (fc == FailureClass::SafetyFault || fc == FailureClass::SuspectedObstruction) {
            snapshot_.faultLatched = true;
            if (hw) {
                snapshot_.hardwareFaultLatched = true;
            }
            snapshot_.rehomeAuthorizedForNextBegin = false;
            rehomeInProgress_ = false;
            snapshot_.haltsLocalSorting = true;
            if (!wasAlreadyLatched) {
                snapshot_.faultSourceState = lastActiveNonTerminalState_;
                ++snapshot_.faultLatchCount;
            }
            latchedFromGenericSorterFault_ = false;
            snapshot_.activeClass = fc;
            snapshot_.activeCode = code;
            snapshot_.activeJam = jam;
            snapshot_.inferredJam = (jam != JamInferenceKind::None);
            if (snapshot_.inferredJam && !wasAlreadyJam) {
                ++snapshot_.inferredJamCount;
            }
        } else if (!wasAlreadyLatched) {
            snapshot_.activeClass = fc;
            snapshot_.activeCode = code;
        }
        oledDirty_ = true;
    }
}

RecoveryReadinessReport FaultSupervisor::evaluateRecovery(const RecoveryRequestInput& request) const {
    RecoveryReadinessReport rep{};
    if (!initialized_) {
        rep.allowed = false;
        rep.unmetMask = kRecoveryUnmetNotInitialized;
        return rep;
    }

    const auto& c = request.current;
    const auto& h = c.health;
    uint16_t mask = kRecoveryUnmetNone;

    const bool stateEligible = isValidSystemState(c.sorterState) && isRecoveryEligibleState(c.sorterState);

    const bool activeHwOrSensorFault =
        h.hardwareFaultPinActive ||
        h.guideFaultActive ||
        h.cleanupFailed ||
        h.lastColorError == hardware::ColorSensorError::NotInitialized ||
        h.lastColorError == hardware::ColorSensorError::DeviceNotFound ||
        h.lastColorError == hardware::ColorSensorError::ReadFailed ||
        h.lastSizeError == hardware::SizeSensorError::NotInitialized ||
        h.lastAcquisitionError == AcquisitionError::ColorReadFailed ||
        h.lastAcquisitionError == AcquisitionError::SizeReadFailed ||
        h.lastAcquisitionError == AcquisitionError::TimingViolation ||
        h.lastAcquisitionError == AcquisitionError::DeadlineExceeded ||
        h.lastAcquisitionError == AcquisitionError::InterlockLost;

    rep.faultConditionCleared =
        stateEligible &&
        (!snapshot_.faultLatched || request.localOperatorRecoveryAck) &&
        !activeHwOrSensorFault;
    if (!rep.faultConditionCleared) {
        mask |= kRecoveryUnmetFaultNotAcknowledged;
    }

    rep.sensorsReady =
        h.colorSensorReady &&
        h.sizeSensorReady &&
        !c.acquisitionActive &&
        h.presenceDrained &&
        !h.cleanupFailed &&
        h.lastColorError != hardware::ColorSensorError::NotInitialized &&
        h.lastColorError != hardware::ColorSensorError::DeviceNotFound &&
        h.lastSizeError != hardware::SizeSensorError::NotInitialized;
    if (!rep.sensorsReady) {
        mask |= kRecoveryUnmetSensorNotReady;
    }

    // C-05: Verify gate & guide readiness, valid GateState, no active motion, and no unresolved route loss!
    const bool validGate = isValidGateState(c.gateState);
    const bool gateReadyOrColdDetached =
        validGate &&
        c.gateState != hardware::GateState::Fault &&
        (c.gateState == hardware::GateState::Detached || c.gateReady);

    const bool coldBootGuideAllowed =
        !h.guideFaultActive &&
        c.gateState == hardware::GateState::Detached &&
        (c.sorterState == SystemState::Uninitialized ||
         (c.sorterState == SystemState::Fault && snapshot_.faultSourceState == SystemState::Uninitialized)) &&
        snapshot_.activeCode != FailureCode::ActuatorRouteLost &&
        snapshot_.activeCode != FailureCode::ActuatorCommandFailed;
    const bool guideReadyOk = !h.guideFaultActive && (c.guideReady || coldBootGuideAllowed);

    rep.actuatorsReady =
        !h.hardwareFaultPinActive &&
        gateReadyOrColdDetached &&
        guideReadyOk &&
        !c.gateMoving &&
        !c.guideMoving;
    if (!rep.actuatorsReady) {
        mask |= kRecoveryUnmetActuatorNotReady;
    }

    rep.calibrationReady = !hasCalibrationError(h);
    if (!rep.calibrationReady) {
        mask |= kRecoveryUnmetCalibrationNotReady;
    }

    rep.modelReady = !hasModelNotReadyError(h);
    if (!rep.modelReady) {
        mask |= kRecoveryUnmetModelNotReady;
    }

    const bool chamberEmptyLive = isEmptyLive(c.presence);
    rep.clearanceConfirmed = h.gatePathClear && h.downstreamClear && chamberEmptyLive;
    if (!rep.clearanceConfirmed) {
        mask |= kRecoveryUnmetClearanceNotConfirmed;
    }

    // Remote V4=1 MUST NEVER satisfy local operator authorization or clear a latched fault!
    rep.localOperatorAuthorized =
        request.localOperatorRecoveryAck &&
        request.localRehomeAuthorized &&
        !h.localStopRequested;
    if (!rep.localOperatorAuthorized) {
        mask |= kRecoveryUnmetLocalOperatorAuth;
    }

    const bool timingGateMismatch = h.productionArmed && !h.productionTimingGateClosed;
    rep.timingValid =
        !h.timingOverrunObserved &&
        !timingGateMismatch &&
        (!timingOverrunLatched_ || request.localOperatorRecoveryAck);
    if (!rep.timingValid) {
        mask |= kRecoveryUnmetTimingInvalid;
    }

    rep.noPendingOutcome = !c.hasPendingOutcome;
    if (!rep.noPendingOutcome) {
        mask |= kRecoveryUnmetPendingOutcome;
    }

    rep.noStaleCycle = !c.staleCycleActive;
    if (!rep.noStaleCycle) {
        mask |= kRecoveryUnmetStaleCycle;
    }

    // M-02: Only flag remoteBypassAttempted when remote V4=1 tries to bypass missing local auth.
    rep.remoteBypassAttempted = request.remoteAutoEnableRequested && !rep.localOperatorAuthorized;
    rep.unmetMask = mask;
    rep.allowed = (mask == kRecoveryUnmetNone);
    return rep;
}

RecoveryReadinessReport FaultSupervisor::attemptRecovery(const RecoveryRequestInput& request) {
    const auto rep = evaluateRecovery(request);
    if (!initialized_) {
        return rep;
    }

    ++snapshot_.recoveryAttemptCount;
    if (!rep.allowed) {
        ++snapshot_.recoveryRejectedCount;
        if (rep.remoteBypassAttempted) {
            ++snapshot_.remoteRecoveryBypassBlockedCount;
        }
        return rep;
    }

    // Clear latched fault/jam/timing state and reset stale pre-recovery cycle context (I-06).
    snapshot_.faultLatched = false;
    snapshot_.hardwareFaultLatched = false;
    timingOverrunLatched_ = false;
    latchedFromGenericSorterFault_ = false;
    faultStateAcknowledged_ = (request.current.sorterState == SystemState::Fault);
    snapshot_.activeClass = FailureClass::None;
    snapshot_.activeCode = FailureCode::None;
    snapshot_.activeJam = JamInferenceKind::None;
    snapshot_.inferredJam = false;
    snapshot_.haltsLocalSorting = false;
    snapshot_.consecutiveBadEchoCount = 0u;
    lastPresencePingId_ = 0u;

    hasStateClock_ = false;
    lastActiveNonTerminalState_ = SystemState::Uninitialized;
    hasLastActivePresence_ = false;
    lastActivePresence_ = {};
    lastActiveGatePathClear_ = true;
    lastActiveDownstreamClear_ = true;
    lastActiveCommandedOpen_ = false;
    lastActiveChamberExit_ = false;

    missingExitClockActive_ = false;
    waitingSettleExitObserved_ = false;
    persistentPresenceClockActive_ = false;
    gateClosureClockActive_ = false;
    clearanceClockActive_ = false;
    motionClockActive_ = false;

    rehomeInProgress_ = false;
    snapshot_.rehomeAuthorizedForNextBegin = true;
    snapshot_.disarmed =
        !(request.current.health.productionArmed && request.current.health.productionTimingGateClosed);
    ++snapshot_.recoverySuccessCount;
    oledDirty_ = true;
    return rep;
}

void FaultSupervisor::notifyRehomeStarted() {
    if (snapshot_.rehomeAuthorizedForNextBegin && !snapshot_.faultLatched && !snapshot_.disarmed) {
        snapshot_.rehomeAuthorizedForNextBegin = false;
        rehomeInProgress_ = true;
    } else {
        snapshot_.rehomeAuthorizedForNextBegin = false;
        rehomeInProgress_ = false;
    }
}

void FaultSupervisor::disarm() {
    snapshot_.disarmed = true;
    snapshot_.rehomeAuthorizedForNextBegin = false;
    rehomeInProgress_ = false;
    oledDirty_ = true;
}

cloud::LocalSafetyGates FaultSupervisor::buildLocalSafetyGates(const FaultObservationInput& input) const {
    cloud::LocalSafetyGates gates{};
    if (!initialized_) {
        return gates;  // Strictly fail-closed (disarmed, timingGateClosed=false).
    }
    gates.timingGateClosed =
        input.health.productionTimingGateClosed &&
        !timingOverrunLatched_ &&
        !input.health.timingOverrunObserved;
    gates.productionArmed =
        input.health.productionArmed &&
        gates.timingGateClosed &&
        !snapshot_.disarmed;
    gates.calibrationReady = !hasCalibrationError(input.health);
    gates.modelReady = !hasModelNotReadyError(input.health);
    // Both safety faults AND inferred jams set hardwareFaultActive for Blynk V4/V14 gating
    // so remote auto-enable is always rejected with HardwareFaultActive and V14 stays 0!
    gates.hardwareFaultActive =
        snapshot_.faultLatched ||
        input.health.hardwareFaultPinActive ||
        input.health.guideFaultActive;
    // I-05: Rehome token stays active during the single Uninitialized rehome after notifyRehomeStarted(),
    // and is gated by !snapshot_.disarmed && !snapshot_.faultLatched.
    const bool rehomeTokenActive =
        snapshot_.rehomeAuthorizedForNextBegin ||
        (rehomeInProgress_ && input.sorterState == SystemState::Uninitialized);
    gates.rehomeAuthorized = rehomeTokenActive && !snapshot_.faultLatched && !snapshot_.disarmed;
    gates.gatePathClear = input.health.gatePathClear;
    gates.downstreamClear = input.health.downstreamClear;
    gates.staleCycleActive = input.staleCycleActive;
    gates.localStopRequested = input.health.localStopRequested;
    return gates;
}

cloud::SystemLiveStatus FaultSupervisor::buildLiveStatus(const FaultObservationInput& input) const {
    cloud::SystemLiveStatus live{};
    live.sorterState = isValidSystemState(input.sorterState) ? input.sorterState : SystemState::Fault;
    live.safetyGates = buildLocalSafetyGates(input);
    return live;
}

SorterPermission FaultSupervisor::computeEffectiveSorterPermission(
    const cloud::CloudClient& cloud,
    const FaultObservationInput& input
) const {
    SorterPermission perm{};
    if (!initialized_) {
        return perm;  // Fail-closed
    }
    const auto gates = buildLocalSafetyGates(input);
    perm = cloud.computeSorterPermission(gates);

    // Refine hardwareFault vs non-hardware stop for OrangeSorter::measurementHold():
    // actual electrical/sensor/bus/actuator/timing faults forbid Wire cleanup;
    // non-hardware stops/jams halt OrangeSorter via enabled=false + stop=true.
    perm.hardwareFault =
        snapshot_.hardwareFaultLatched ||
        input.health.hardwareFaultPinActive ||
        input.health.guideFaultActive;
    if (snapshot_.faultLatched) {
        perm.enabled = false;
        perm.stop = true;
        perm.rehome = false;
    }
    if (snapshot_.disarmed) {
        perm.enabled = false;
        perm.rehome = false;
    }
    return perm;
}

bool FaultSupervisor::formatOledStatus(
    char (&outTitle)[kOledStatusLineCap],
    char (&outDetail)[kOledStatusLineCap],
    bool isOnline
) const {
    outTitle[0] = '\0';
    outDetail[0] = '\0';
    if (!initialized_) {
        copyBounded21(outTitle, "UNINIT [DISARMED]");
        copyBounded21(outDetail, "LOCAL INIT REQ");
        return false;
    }

    if (snapshot_.faultLatched) {
        switch (snapshot_.activeCode) {
            case FailureCode::MissingConfirmedExitJam:
                copyBounded21(outTitle, "FAULT: JAM NO EXIT");
                copyBounded21(outDetail, "CLR CHUTE + REHOME");
                break;
            case FailureCode::GateClosureObstructionJam:
                copyBounded21(outTitle, "FAULT: JAM GATE");
                copyBounded21(outDetail, "CHK S1 + REHOME");
                break;
            case FailureCode::PostExitClearanceObstructionJam:
                copyBounded21(outTitle, "FAULT: JAM CLEAR");
                copyBounded21(outDetail, "CHK CHUTE + REHOME");
                break;
            case FailureCode::PersistentChamberOccupancyJam:
                copyBounded21(outTitle, "FAULT: JAM OCCUPIED");
                copyBounded21(outDetail, "REMOVE FRUIT+REHOME");
                break;
            case FailureCode::MotionDeadlineStagnation:
                copyBounded21(outTitle, "FAULT: JAM MOTION");
                copyBounded21(outDetail, "CHK SERVO + REHOME");
                break;
            case FailureCode::SensorInitFailed:
            case FailureCode::ColorSensorBusFault:
            case FailureCode::CleanupFailed:
                copyBounded21(outTitle, "FAULT: SENSOR I2C");
                copyBounded21(outDetail, "CHK TCS + REHOME");
                break;
            case FailureCode::UltrasonicEchoFault:
            case FailureCode::AmbiguousPresence:
                copyBounded21(outTitle, "FAULT: ECHO SENSOR");
                copyBounded21(outDetail, "CHK HCSR04 + REHOME");
                break;
            case FailureCode::ActuatorCommandFailed:
            case FailureCode::ActuatorRouteLost:
                copyBounded21(outTitle, "FAULT: ACTUATOR");
                copyBounded21(outDetail, "CHK S1/S2 + REHOME");
                break;
            case FailureCode::TimingOverrun:
                copyBounded21(outTitle, "FAULT: TIMING OPT-A");
                copyBounded21(outDetail, "ACK + REHOME REQ");
                break;
            case FailureCode::InvalidCalibration:
                copyBounded21(outTitle, "FAULT: BAD CALIB");
                copyBounded21(outDetail, "LOAD CAL + REHOME");
                break;
            case FailureCode::ModelNotReady:
                copyBounded21(outTitle, "FAULT: MODEL UNREADY");
                copyBounded21(outDetail, "LOAD MODEL + REHOME");
                break;
            default:
                copyBounded21(outTitle, "FAULT: SAFETY STOP");
                copyBounded21(outDetail, "INSPECT + REHOME");
                break;
        }
        return true;
    }

    if (snapshot_.activeClass == FailureClass::InvalidFruitOrMeasurement) {
        if (snapshot_.activeCode == FailureCode::ModelNotReady) {
            copyBounded21(outTitle, "HOLD: MODEL UNREADY");
            copyBounded21(outDetail, "LOAD MODEL + REHOME");
        } else {
            copyBounded21(outTitle, "HOLD: INVALID FRUIT");
            copyBounded21(outDetail, "CHK FRUIT + REHOME");
        }
        return true;
    }

    if (snapshot_.activeClass == FailureClass::RecoverableOperational) {
        if (snapshot_.activeCode == FailureCode::StartupChamberOccupied) {
            copyBounded21(outTitle, "HOLD: CHAMBER OCC");
            copyBounded21(outDetail, "CLEAR + REHOME");
        } else {
            copyBounded21(outTitle, "HOLD: PAUSED/STOP");
            copyBounded21(outDetail, "LOCAL RESUME REQ");
        }
        return true;
    }

    if (snapshot_.disarmed) {
        copyBounded21(outTitle, isOnline ? "DISARMED [ONLINE]" : "DISARMED [OFFLINE]");
        copyBounded21(outDetail, snapshot_.offlineQueueOverflow ? "QUEUE FULL: LOCAL OK" : "LOCAL AUTH REQ");
        return true;
    }

    copyBounded21(outTitle, isOnline ? "READY [ONLINE]" : "READY [OFFLINE]");
    if (snapshot_.offlineQueueOverflow) {
        copyBounded21(outDetail, "QUEUE FULL: LOCAL OK");
    } else if (snapshot_.serialBackpressureActive) {
        copyBounded21(outDetail, "SERIAL BUSY: WAIT");
    } else {
        copyBounded21(outDetail, "SORTING ACTIVE");
    }
    return true;
}

hardware::DisplayError FaultSupervisor::syncFaultDisplayIfAllowed(
    hardware::Display& display,
    SystemState sorterState,
    bool sensorBusIdle,
    bool isOnline,
    bool& outFlushed
) {
    outFlushed = false;
    if (!initialized_) {
        return hardware::DisplayError::NotInitialized;
    }
    const bool needsSync = oledDirty_ || !lastOledSyncedOnline_.has_value() || *lastOledSyncedOnline_ != isOnline;
    if (!needsSync || !SortingOutcomePipeline::canFlushFullDisplay(sorterState, sensorBusIdle)) {
        return hardware::DisplayError::Ok;
    }

    char title[kOledStatusLineCap]{};
    char detail[kOledStatusLineCap]{};
    if (!formatOledStatus(title, detail, isOnline)) {
        return hardware::DisplayError::RenderFailed;
    }

    const auto err = display.showStatus(title, detail, isOnline);
    if (err == hardware::DisplayError::Ok) {
        oledDirty_ = false;
        lastOledSyncedOnline_ = isOnline;
        outFlushed = true;
    }
    return err;
}

}  // namespace orange_sorter::application
