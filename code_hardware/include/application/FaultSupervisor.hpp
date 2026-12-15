#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "application/CooperativeAcquisition.hpp"
#include "application/FruitPresenceTracker.hpp"
#include "application/OrangeSorter.hpp"
#include "application/SortingEventLogger.hpp"
#include "application/SortingOutcomePipeline.hpp"
#include "classification/Classifier.hpp"
#include "cloud/CloudClient.hpp"
#include "cloud/NetworkTimeService.hpp"
#include "config/SystemConfig.hpp"
#include "hardware/ColorSensor.hpp"
#include "hardware/Display.hpp"
#include "hardware/GateActuator.hpp"
#include "hardware/SizeSensor.hpp"
#include "hardware/SortingActuator.hpp"

namespace orange_sorter::application {

inline constexpr std::size_t kOledStatusLineCap = 22u;  // 21 visible columns (Stage 3 SSD1306) + NUL
inline constexpr uint8_t kMinAmbiguousEchoStreakLimit = 1u;
inline constexpr uint8_t kMaxAmbiguousEchoStreakLimit = 50u;

// Strict priority ordering: None < CommunicationFailure < RecoverableOperational
// < InvalidFruitOrMeasurement < SuspectedObstruction < SafetyFault.
// CommunicationFailure NEVER halts local sorting.
enum class FailureClass : uint8_t {
    None = 0,
    CommunicationFailure = 1,
    RecoverableOperational = 2,
    InvalidFruitOrMeasurement = 3,
    SuspectedObstruction = 4,
    SafetyFault = 5
};

// Explicit 21-mode cross-component failure taxonomy (Stage 16 §4).
enum class FailureCode : uint8_t {
    None = 0,
    SensorInitFailed,
    ColorSensorBusFault,
    CleanupFailed,
    UltrasonicEchoFault,
    AmbiguousPresence,
    InvalidCalibration,
    InvalidMeasurement,
    ClassificationRejected,
    ModelNotReady,
    ActuatorCommandFailed,
    ActuatorRouteLost,
    TimingOverrun,
    AcquisitionDeadlineExceeded,
    MotionDeadlineStagnation,
    MissingConfirmedExitJam,
    GateClosureObstructionJam,
    PostExitClearanceObstructionJam,
    PersistentChamberOccupancyJam,
    GateClearanceLost,
    DownstreamClearanceLost,
    UnexpectedChamberArrival,
    UnexpectedChamberEmpty,
    StartupChamberOccupied,
    InterlockViolation,
    LocalStopRequested,
    RemoteStopRequested,
    NetworkUnavailable,
    SerialOutputUnavailable,
    OfflineQueueOverflow
};

// Bounded inferred jam categories derived solely from locked BOM observables.
enum class JamInferenceKind : uint8_t {
    None = 0,
    MissingConfirmedExit,
    PersistentChamberOccupancy,
    GateClosureObstruction,
    MotionDeadlineStagnation,
    PostExitClearanceObstruction
};

// State-specific safe actuator containment action.
// Unconditional detach of both servos is intentionally excluded as a universal response.
enum class ActuatorContainmentAction : uint8_t {
    HoldClosedCommand = 0,
    HoldOpen_DoNotAutoClose,
    HoldCommand_AbortClose,
    HoldCommand,
    HoldTarget_InterlockLocked,
    ReportRouteLost_ManualInspect,
    HoldSafeOrDisarm
};

enum class FaultSupervisorError : uint8_t {
    Ok = 0,
    NotInitialized,
    InvalidConfig,
    TimingOverrun
};

// Bitmask flags for RecoveryReadinessReport::unmetMask (zero silent failures).
inline constexpr uint16_t kRecoveryUnmetNone = 0u;
inline constexpr uint16_t kRecoveryUnmetFaultNotAcknowledged = 1u << 0;
inline constexpr uint16_t kRecoveryUnmetSensorNotReady = 1u << 1;
inline constexpr uint16_t kRecoveryUnmetActuatorNotReady = 1u << 2;
inline constexpr uint16_t kRecoveryUnmetCalibrationNotReady = 1u << 3;
inline constexpr uint16_t kRecoveryUnmetModelNotReady = 1u << 4;
inline constexpr uint16_t kRecoveryUnmetClearanceNotConfirmed = 1u << 5;
inline constexpr uint16_t kRecoveryUnmetLocalOperatorAuth = 1u << 6;
inline constexpr uint16_t kRecoveryUnmetTimingInvalid = 1u << 7;
inline constexpr uint16_t kRecoveryUnmetPendingOutcome = 1u << 8;
inline constexpr uint16_t kRecoveryUnmetStaleCycle = 1u << 9;
inline constexpr uint16_t kRecoveryUnmetNotInitialized = 1u << 10;

// Honest locked-BOM observability limits (Stage 16 §5-§6).
struct BomObservabilityLimits {
    bool canMeasureShaftPosition = false;
    bool canMeasureTorque = false;
    bool canMeasureStallCurrent = false;
    bool canConfirmPhysicalBinArrival = false;
    bool canSenseDownstreamBeyondChamber = false;
    bool automaticClearCyclingAllowed = false;
    bool softwareStopIsNotHardwareEstop = true;
    bool powerLossSafetyNotGuaranteedByFirmware = true;
};

struct StateContainmentPlan {
    SystemState sourceState = SystemState::Uninitialized;
    ActuatorContainmentAction gateS1Action = ActuatorContainmentAction::HoldClosedCommand;
    ActuatorContainmentAction guideS2Action = ActuatorContainmentAction::HoldCommand;
    bool unconditionalDetachBothForbidden = true;
    bool allowAutoClearCycling = false;
    bool allowS2Movement = false;
    bool allowRelease = false;
    bool allowWireCleanup = false;
    bool requiresManualInspection = false;
    bool requiresExplicitRehome = false;
    bool softwareStopIsNotHardwareEstop = true;
    bool powerLossSafetyNotGuaranteedByFirmware = true;
};

// Provisional, calibration-ready bounded jam detection windows (STD-CAL-01).
// All physical values must be qualified empirically under 002-empirical-protocol.md.
struct JamDetectionPolicy {
    uint32_t missingExitWindowMs = 1'600u;           // [PROVISIONAL] WaitingSettle / open release without exit
    uint32_t persistentPresenceWindowMs = 5'000u;    // [PROVISIONAL] Sustained occupied in Uninit/Idle/FruitDetected
    uint32_t gateClosureObstructionWindowMs = 150u;  // [PROVISIONAL] Non-empty or path blocked in ClosingGate
    uint32_t motionStagnationWindowMs = 900u;        // [PROVISIONAL] Bounded motion stagnation guard
    uint32_t clearanceObstructionWindowMs = 800u;    // [PROVISIONAL] Post-exit clearance stuck in WaitingClearance
    uint8_t ambiguousEchoStreakLimit = 5u;           // [PROVISIONAL] Consecutive bad/ambiguous echoes (1..50)
    bool calibrationProvisional = true;
};

struct FaultSupervisorConfig {
    JamDetectionPolicy jamPolicy{};
    // Strict Option A healthy tick budget (<= 4,000 us); never claims 8,000 us acquisition fault allowance.
    uint32_t maxTickDurationUs = config::SystemConfig::kHealthyTickUs;
};

// Cross-component health snapshot supplied read-only each tick.
struct SubsystemHealthInput {
    bool colorSensorReady = false;
    hardware::ColorSensorError lastColorError = hardware::ColorSensorError::Ok;
    bool sizeSensorReady = false;
    hardware::SizeSensorError lastSizeError = hardware::SizeSensorError::Ok;
    AcquisitionError lastAcquisitionError = AcquisitionError::Ok;
    bool cleanupFailed = false;
    bool calibrationReady = false;
    bool modelReady = false;
    classification::ClassifierError lastClassifierError = classification::ClassifierError::Ok;
    bool hardwareFaultPinActive = false;
    bool guideFaultActive = false;
    bool timingOverrunObserved = false;
    bool productionTimingGateClosed = false;  // Fail-closed default (OPEN)
    bool productionArmed = false;             // Fail-closed default (DISARMED)
    bool localStopRequested = false;
    bool gatePathClear = false;
    bool downstreamClear = false;
    bool presenceDrained = false;

    // Non-safety communication & auxiliary diagnostics (NEVER halt local sorting).
    bool wifiConnected = false;
    bool ntpSynchronized = false;
    bool blynkConnected = false;
    cloud::BlynkFailureReason lastBlynkFailure = cloud::BlynkFailureReason::None;
    EventLogError lastSerialLogError = EventLogError::Ok;
    bool serialBackpressureActive = false;
    bool offlineQueueOverflow = false;
    uint16_t offlineQueueOccupancy = 0u;
};

struct FaultObservationInput {
    uint32_t nowMs = 0u;
    SystemState sorterState = SystemState::Uninitialized;
    bool acquisitionActive = false;
    bool hasPendingOutcome = false;
    bool staleCycleActive = false;
    PresenceView presence{};
    uint32_t presencePingId = 0u;
    bool presenceSampleUpdated = false;
    bool gateReady = false;
    hardware::GateState gateState = hardware::GateState::Detached;
    bool gateMoving = false;
    bool guideReady = false;
    bool guideMoving = false;
    float guideAngleDeg = 0.0f;
    bool measurementHoldAllowsWire = false;
    bool remotePaused = false;
    SubsystemHealthInput health{};
};

struct RecoveryRequestInput {
    FaultObservationInput current{};
    bool localOperatorRecoveryAck = false;
    bool localRehomeAuthorized = false;
    // Explicitly tracked so remote V4=1 attempts to bypass local recovery are rejected & counted.
    bool remoteAutoEnableRequested = false;
};

struct RecoveryReadinessReport {
    bool allowed = false;
    uint16_t unmetMask = kRecoveryUnmetNotInitialized;
    bool remoteBypassAttempted = false;
    bool faultConditionCleared = false;
    bool sensorsReady = false;
    bool actuatorsReady = false;
    bool calibrationReady = false;
    bool modelReady = false;
    bool clearanceConfirmed = false;
    bool localOperatorAuthorized = false;
    bool timingValid = false;
    bool noPendingOutcome = false;
    bool noStaleCycle = false;
};

struct FaultDiagnosticSnapshot {
    bool initialized = false;
    bool disarmed = true;
    bool faultLatched = false;
    bool hardwareFaultLatched = false;
    bool rehomeAuthorizedForNextBegin = false;
    bool haltsLocalSorting = false;

    FailureClass activeClass = FailureClass::None;
    FailureCode activeCode = FailureCode::None;
    JamInferenceKind activeJam = JamInferenceKind::None;
    bool inferredJam = false;
    SystemState faultSourceState = SystemState::Uninitialized;
    StateContainmentPlan containment{};
    BomObservabilityLimits observability{};

    // Raw observations explicitly separated from inferredJam.
    PresenceState lastObservedPresence = PresenceState::Unknown;
    std::optional<PresenceEcho> lastObservedEcho{};
    hardware::GateState lastObservedGateState = hardware::GateState::Detached;
    bool lastObservedGateReady = false;
    bool lastObservedGuideReady = false;
    float lastObservedGuideAngleDeg = 0.0f;
    uint32_t currentStateDwellMs = 0u;
    uint8_t consecutiveBadEchoCount = 0u;

    // Single-owner outcome correlation (read-only from SortingOutcomePipeline).
    bool hasObservedOutcome = false;
    uint32_t lastObservedOutcomeCycleId = 0u;
    CycleDisposition lastOutcomeDisposition = CycleDisposition::Fault;
    CycleReason lastOutcomeReason = CycleReason::None;
    bool lastOutcomeCommandedOpen = false;
    bool lastOutcomeChamberExit = false;
    bool lastOutcomeFaultAfterExit = false;
    bool physicalBinArrivalConfirmed = false;  // Always false on locked BOM

    // Non-halting communication diagnostics.
    bool communicationDegraded = false;
    bool networkUnavailable = false;
    bool serialBackpressureActive = false;
    bool offlineQueueOverflow = false;

    // Cumulative counters & scheduling-order invariant diagnostics.
    uint32_t faultLatchCount = 0u;
    uint32_t inferredJamCount = 0u;
    uint32_t rejectionCount = 0u;
    uint32_t faultAfterExitCount = 0u;
    uint32_t recoveryAttemptCount = 0u;
    uint32_t recoverySuccessCount = 0u;
    uint32_t recoveryRejectedCount = 0u;
    uint32_t remoteRecoveryBypassBlockedCount = 0u;
    uint32_t missedPipelineSnapshotCount = 0u;
    bool pipelineOrderingViolationDetected = false;
    uint32_t timingOverrunCount = 0u;
    uint32_t lastTickDurationUs = 0u;
    bool lastTickOverrun = false;
};

struct FaultStepResult {
    FaultSupervisorError error = FaultSupervisorError::Ok;
    bool newlyLatchedFault = false;
    bool newlyInferredJam = false;
    FailureClass activeClass = FailureClass::None;
    FailureCode activeCode = FailureCode::None;
    StateContainmentPlan containment{};
    uint32_t elapsedUs = 0u;
    bool timingOverrun = false;
};

bool validateJamDetectionPolicy(const JamDetectionPolicy& policy);
bool validateFaultSupervisorConfig(const FaultSupervisorConfig& config);

StateContainmentPlan evaluateStateContainment(
    SystemState state,
    FailureClass failureClass,
    FailureCode failureCode,
    hardware::GateState gateState,
    bool gateReady,
    bool guideReady,
    bool commandedOpen,
    bool chamberExit,
    bool holdAllowsWire
);

const char* failureClassToString(FailureClass fc);
const char* failureCodeToString(FailureCode code);
const char* jamInferenceToString(JamInferenceKind jam);

/**
 * @brief Cross-component failure classifier, bounded BOM-only jam detector,
 *        state-specific containment advisor, recovery readiness gate, and
 *        diagnostic projector (Stage 16).
 *
 * Architectural boundaries:
 * - Preserves OrangeSorter as the SINGLE sorting FSM and SINGLE actuator owner.
 * - Preserves SortingOutcomePipeline as the SINGLE OrangeSorter::takeOutcome() consumer.
 * - Zero heap allocation, zero C++ exceptions, O(1) per tick within Option A <= 4,000 us.
 * - Never performs automatic repeated actuator cycling to clear a suspected jam.
 * - Never uses unconditional detach of both servos as a universal fault response.
 * - Never lets WiFi/Blynk/Serial/OfflineQueue communication failures halt local sorting.
 * - Never lets remote Blynk V4=1 clear a fault or bypass local recovery readiness.
 * - Always starts and resets strictly DISARMED.
 */
class FaultSupervisor {
public:
    FaultSupervisor() = default;
    FaultSupervisor(const FaultSupervisor&) = delete;
    FaultSupervisor& operator=(const FaultSupervisor&) = delete;

    FaultSupervisorError begin(const FaultSupervisorConfig& config = {});

    // Bounded O(1) per-tick cross-component observation & bounded jam/fault classification.
    FaultStepResult observeTick(
        const FaultObservationInput& input,
        const cloud::MonotonicClockPort* optionalClock = nullptr
    );

    // Read-only observation of Stage 12 SortingOutcomePipeline (0 takeOutcome() calls).
    // Detects snapshot-overwrite ordering violations when snapshotVersion jumps by > 1.
    bool observePipeline(const SortingOutcomePipeline& pipeline, bool& outMissedSnapshots);

    // Correlate one validated Stage 11 SortingEventRecord directly (does not mutate counters).
    void observeOutcomeRecord(const SortingEventRecord& event);

    // Pure read-only evaluation of all 8+ mandatory Stage 16 §7 recovery preconditions.
    RecoveryReadinessReport evaluateRecovery(const RecoveryRequestInput& request) const;

    // Explicit local recovery gate: clears latched fault and authorizes one controlled rehome
    // ONLY when all preconditions pass with local operator authorization (never remote V4=1).
    RecoveryReadinessReport attemptRecovery(const RecoveryRequestInput& request);

    // Consumes the single-shot rehome authorization once OrangeSorter::begin() accepts it.
    void notifyRehomeStarted();

    // Synthesizes fail-closed LocalSafetyGates / SystemLiveStatus for Stage 14 Blynk V7/V14.
    cloud::LocalSafetyGates buildLocalSafetyGates(const FaultObservationInput& input) const;
    cloud::SystemLiveStatus buildLiveStatus(const FaultObservationInput& input) const;

    // Combines CloudClient remote pause state with local safety/jam latches while preserving
    // Option A hardwareFault vs non-hardware stop distinction for MeasurementHold::allowsWire().
    SorterPermission computeEffectiveSorterPermission(
        const cloud::CloudClient& cloud,
        const FaultObservationInput& input
    ) const;

    // Deterministic 21-column OLED fault/status text formatter (Stage 3 Display contract).
    bool formatOledStatus(
        char (&outTitle)[kOledStatusLineCap],
        char (&outDetail)[kOledStatusLineCap],
        bool isOnline
    ) const;

    // Option A-guarded OLED status flush (calls Display::showStatus ONLY in quiescent Hold/Fault
    // with sensorBusIdle == true via SortingOutcomePipeline::canFlushFullDisplay).
    hardware::DisplayError syncFaultDisplayIfAllowed(
        hardware::Display& display,
        SystemState sorterState,
        bool sensorBusIdle,
        bool isOnline,
        bool& outFlushed
    );

    // Synchronize disarmed state with ProductionApplication::disarm() without clearing latched
    // faults, bypassing recovery gates, or resetting pending outcomes (I-01).
    void disarm();

    // Session reset: preserves validated config, clears latches/cycle context, returns DISARMED.
    void resetSession();
    // Full power-loss / restart reset: clears all state and returns DISARMED & Uninitialized.
    void reset();

    FaultDiagnosticSnapshot snapshot() const { return snapshot_; }
    bool isInitialized() const { return initialized_; }
    bool isDisarmed() const { return snapshot_.disarmed; }
    bool hasLatchedFault() const { return snapshot_.faultLatched; }
    bool isRehomeAuthorized() const { return snapshot_.rehomeAuthorizedForNextBegin; }

private:
    FaultSupervisorConfig config_{};
    FaultDiagnosticSnapshot snapshot_{};
    bool initialized_ = false;
    bool timingOverrunLatched_ = false;
    bool faultStateAcknowledged_ = false;
    bool latchedFromGenericSorterFault_ = false;
    bool rehomeInProgress_ = false;
    bool lastObservedRemotePaused_ = false;

    bool hasStateClock_ = false;
    SystemState currentState_ = SystemState::Uninitialized;
    SystemState lastActiveNonTerminalState_ = SystemState::Uninitialized;
    uint32_t stateEnteredAtMs_ = 0u;

    bool missingExitClockActive_ = false;
    uint32_t missingExitSinceMs_ = 0u;
    bool waitingSettleExitObserved_ = false;

    bool persistentPresenceClockActive_ = false;
    uint32_t persistentPresenceSinceMs_ = 0u;

    bool gateClosureClockActive_ = false;
    uint32_t gateClosureSinceMs_ = 0u;

    bool clearanceClockActive_ = false;
    uint32_t clearanceSinceMs_ = 0u;

    bool motionClockActive_ = false;
    uint32_t motionSinceMs_ = 0u;

    uint32_t lastPresencePingId_ = 0u;

    bool hasLastActivePresence_ = false;
    PresenceView lastActivePresence_{};
    bool lastActiveGatePathClear_ = true;
    bool lastActiveDownstreamClear_ = true;
    bool lastActiveCommandedOpen_ = false;
    bool lastActiveChamberExit_ = false;

    bool hasObservedPipelineSnapshot_ = false;
    uint32_t lastObservedSnapshotVersion_ = 0u;
    bool hasObservedOutcomeCycle_ = false;
    uint32_t lastObservedOutcomeCycleId_ = 0u;
    bool oledDirty_ = false;
    std::optional<bool> lastOledSyncedOnline_{};
};

}  // namespace orange_sorter::application
