#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <unity.h>

#include "application/FaultSupervisor.hpp"
#include "cloud/CloudClient.hpp"
#include "cloud/NetworkTimeService.hpp"

namespace fault_test {

using namespace orange_sorter;
using namespace orange_sorter::application;
using namespace orange_sorter::cloud;
using namespace orange_sorter::hardware;
using namespace orange_sorter::models;

struct VirtualClock {
    uint64_t nowUs = 1'000'000ULL;
    uint32_t tickCostUs = 250u;
    bool advanceOnUs = false;

    uint32_t ms() const { return static_cast<uint32_t>(nowUs / 1000ULL); }
    uint32_t us() const { return static_cast<uint32_t>(nowUs); }
    void advanceMs(uint32_t dMs) { nowUs += static_cast<uint64_t>(dMs) * 1000ULL; }
    void advanceUs(uint32_t dUs) { nowUs += static_cast<uint64_t>(dUs); }

    MonotonicClockPort port() {
        return {
            this,
            [](void* ctx) -> uint32_t { return static_cast<VirtualClock*>(ctx)->ms(); },
            [](void* ctx) -> uint32_t {
                auto* c = static_cast<VirtualClock*>(ctx);
                const uint32_t t = c->us();
                if (c->advanceOnUs) {
                    c->nowUs += c->tickCostUs;
                }
                return t;
            }
        };
    }
};

inline FaultObservationInput makeHealthyInput(uint32_t nowMs = 1000u,
                                              SystemState state = SystemState::Idle) {
    FaultObservationInput in{};
    in.nowMs = nowMs;
    in.sorterState = state;
    in.acquisitionActive = (state == SystemState::Measuring);
    in.hasPendingOutcome = false;
    in.staleCycleActive = false;
    in.presence = {PresenceState::Empty, 0u, PresenceEcho::EmptyRange, true, false};
    in.gateReady = true;
    in.gateState = GateState::Closed;
    in.gateMoving = false;
    in.guideReady = true;
    in.guideMoving = false;
    in.guideAngleDeg = 0.0f;
    in.measurementHoldAllowsWire = (state == SystemState::Measuring);
    in.remotePaused = false;

    in.health.colorSensorReady = true;
    in.health.lastColorError = ColorSensorError::Ok;
    in.health.sizeSensorReady = true;
    in.health.lastSizeError = SizeSensorError::Ok;
    in.health.lastAcquisitionError = AcquisitionError::Ok;
    in.health.cleanupFailed = false;
    in.health.calibrationReady = true;
    in.health.modelReady = true;
    in.health.lastClassifierError = classification::ClassifierError::Ok;
    in.health.hardwareFaultPinActive = false;
    in.health.timingOverrunObserved = false;
    in.health.productionTimingGateClosed = false;  // Fail-closed default
    in.health.productionArmed = false;             // Disarmed default
    in.health.localStopRequested = false;
    in.health.gatePathClear = true;
    in.health.downstreamClear = true;
    in.health.presenceDrained = true;

    in.health.wifiConnected = true;
    in.health.ntpSynchronized = true;
    in.health.blynkConnected = true;
    in.health.lastBlynkFailure = BlynkFailureReason::None;
    in.health.lastSerialLogError = EventLogError::Ok;
    in.health.serialBackpressureActive = false;
    in.health.offlineQueueOverflow = false;
    in.health.offlineQueueOccupancy = 0u;
    return in;
}

inline RecoveryRequestInput makeValidRecoveryRequest(uint32_t nowMs = 2000u) {
    RecoveryRequestInput req{};
    req.current = makeHealthyInput(nowMs, SystemState::Fault);
    req.localOperatorRecoveryAck = true;
    req.localRehomeAuthorized = true;
    req.remoteAutoEnableRequested = false;
    return req;
}

inline SortingEventRecord makeEventRecord(uint32_t cycleId,
                                          uint32_t uptimeMs,
                                          CycleDisposition disp,
                                          CycleReason reason,
                                          MaturityCategory mat = MaturityCategory::Matang,
                                          SizeCategory sz = SizeCategory::Sedang,
                                          bool commandedOpen = true,
                                          bool chamberExit = true) {
    CycleOutcome out{};
    out.cycleId = cycleId;
    out.uptimeMs = uptimeMs;
    out.disposition = disp;
    out.reason = reason;
    const bool hasFullRoute = (disp == CycleDisposition::Success || commandedOpen || chamberExit);
    if (hasFullRoute) {
        out.attemptId = cycleId;
        FruitMeasurement m{};
        m.sequenceId = cycleId;
        m.complete = true;
        m.provenance = {42u, CalibrationOrigin::Synthetic};
        m.color = {210u, 150u, 80u, 450u, true, uptimeMs};
        m.size = {100.0f, 70.0f, true, uptimeMs};
        out.measurement = m;

        ClassificationResult cls{};
        cls.maturity = mat;
        cls.size = sz;
        cls.valid = true;
        cls.modelVersion = "test-model-v1";
        out.labels = cls;

        classification::RoutingDecision route{};
        route.provenance = m.provenance;
        route.modelVersion = "test-model-v1";
        if (mat == MaturityCategory::Mentah) {
            route.targetBin = TargetBin::W1_Mentah;
            route.businessGrade = BusinessGrade::NotApplicable;
            out.guideCommandDeg = -35.0f;
        } else if (mat == MaturityCategory::SetengahMatang) {
            route.targetBin = TargetBin::W2_SetengahMatang;
            route.businessGrade = BusinessGrade::NotApplicable;
            out.guideCommandDeg = 0.0f;
        } else {
            route.targetBin = TargetBin::W3_Matang;
            route.businessGrade =
                sz == SizeCategory::Kecil ? BusinessGrade::Ekonomis
                : (sz == SizeCategory::Besar ? BusinessGrade::Premium : BusinessGrade::Standar);
            out.guideCommandDeg = 35.0f;
        }
        out.route = route;
        out.openAccepted = commandedOpen;
        out.commandedOpen = commandedOpen;
        out.chamberExit = chamberExit;
    }

    SortingEventRecord ev{};
    TEST_ASSERT_EQUAL(EventLogError::Ok, mapOutcomeToEventRecord(out, ev));
    return ev;
}

// Independent reference oracle verifying locked Stage 16 safety & BOM contracts.
struct ReferenceSafetyOracle {
    static void assertBomAndSafetyInvariants(const FaultDiagnosticSnapshot& snap) {
        // Locked BOM observability limits must NEVER fabricate capabilities.
        TEST_ASSERT_FALSE(snap.observability.canMeasureShaftPosition);
        TEST_ASSERT_FALSE(snap.observability.canMeasureTorque);
        TEST_ASSERT_FALSE(snap.observability.canMeasureStallCurrent);
        TEST_ASSERT_FALSE(snap.observability.canConfirmPhysicalBinArrival);
        TEST_ASSERT_FALSE(snap.observability.canSenseDownstreamBeyondChamber);
        TEST_ASSERT_FALSE(snap.observability.automaticClearCyclingAllowed);
        TEST_ASSERT_TRUE(snap.observability.softwareStopIsNotHardwareEstop);
        TEST_ASSERT_TRUE(snap.observability.powerLossSafetyNotGuaranteedByFirmware);

        // Target bin / chamber exit is NEVER physical bin landing confirmation.
        TEST_ASSERT_FALSE(snap.physicalBinArrivalConfirmed);

        // Containment plan invariants: NO universal unconditional detach, NO auto clear cycling.
        TEST_ASSERT_TRUE(snap.containment.unconditionalDetachBothForbidden);
        TEST_ASSERT_FALSE(snap.containment.allowAutoClearCycling);
        TEST_ASSERT_FALSE(snap.containment.allowS2Movement);
        TEST_ASSERT_FALSE(snap.containment.allowRelease);
        TEST_ASSERT_TRUE(snap.containment.softwareStopIsNotHardwareEstop);
        TEST_ASSERT_TRUE(snap.containment.powerLossSafetyNotGuaranteedByFirmware);

        // Inferred jam flag MUST match activeJam enum strictly.
        TEST_ASSERT_EQUAL(snap.activeJam != JamInferenceKind::None, snap.inferredJam);

        // CommunicationFailure alone MUST NEVER halt local sorting or latch a safety fault.
        if (!snap.faultLatched && snap.activeClass == FailureClass::CommunicationFailure) {
            TEST_ASSERT_FALSE(snap.haltsLocalSorting);
        }

        // Latched fault MUST always inhibit rehome authorization and halt local sorting.
        if (snap.faultLatched) {
            TEST_ASSERT_TRUE(snap.haltsLocalSorting);
            TEST_ASSERT_FALSE(snap.rehomeAuthorizedForNextBegin);
        }

        // Hardware fault latch is a strict subset of faultLatched.
        if (snap.hardwareFaultLatched) {
            TEST_ASSERT_TRUE(snap.faultLatched);
        }

        // Recovery conservation: attempts == successes + rejections.
        TEST_ASSERT_EQUAL_UINT32(snap.recoveryAttemptCount,
                                 snap.recoverySuccessCount + snap.recoveryRejectedCount);
    }

    // Independent safety invariant verifier for StateContainmentPlan (non-tautological):
    // Checks locked mechanical/electrical safety rules directly rather than mirroring implementation branches.
    static void assertContainmentSafetyInvariants(
        const StateContainmentPlan& got,
        SystemState state,
        FailureClass fc,
        FailureCode code,
        GateState gateState,
        bool gateReady,
        bool guideReady,
        bool commandedOpen,
        bool holdAllowsWire
    ) {
        const bool validState = static_cast<uint8_t>(state) <= static_cast<uint8_t>(SystemState::Hold);
        const SystemState effState = validState ? state : SystemState::Fault;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(effState), static_cast<uint8_t>(got.sourceState));

        // 1. Universal invariants: NEVER detach both servos unconditionally, NEVER auto-cycle, NEVER move S2/release.
        TEST_ASSERT_TRUE(got.unconditionalDetachBothForbidden);
        TEST_ASSERT_FALSE(got.allowAutoClearCycling);
        TEST_ASSERT_FALSE(got.allowS2Movement);
        TEST_ASSERT_FALSE(got.allowRelease);
        TEST_ASSERT_TRUE(got.softwareStopIsNotHardwareEstop);
        TEST_ASSERT_TRUE(got.powerLossSafetyNotGuaranteedByFirmware);

        // 2. Route-loss honesty: lost S1 or S2 route MUST report ReportRouteLost_ManualInspect & require inspection.
        const bool validGate = static_cast<uint8_t>(gateState) <= static_cast<uint8_t>(GateState::Held);
        const bool gateLost = !validGate || !gateReady || gateState == GateState::Detached || gateState == GateState::Fault;
        if (gateLost) {
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ActuatorContainmentAction::ReportRouteLost_ManualInspect),
                                    static_cast<uint8_t>(got.gateS1Action));
            TEST_ASSERT_TRUE(got.requiresManualInspection);
        } else {
            // 3. Anti-pinch invariant: NEVER recommend HoldClosedCommand when gate is Open, Opening, Closing, or Held!
            if (gateState == GateState::Open || gateState == GateState::Opening ||
                gateState == GateState::Closing || gateState == GateState::Held ||
                effState == SystemState::ReleasingFruit || effState == SystemState::WaitingSettle ||
                effState == SystemState::ClosingGate) {
                TEST_ASSERT_NOT_EQUAL(static_cast<uint8_t>(ActuatorContainmentAction::HoldClosedCommand),
                                      static_cast<uint8_t>(got.gateS1Action));
            }
            if (effState == SystemState::ClosingGate || gateState == GateState::Closing || gateState == GateState::Held) {
                TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ActuatorContainmentAction::HoldCommand_AbortClose),
                                        static_cast<uint8_t>(got.gateS1Action));
            } else if (effState == SystemState::ReleasingFruit || effState == SystemState::WaitingSettle ||
                       gateState == GateState::Open || gateState == GateState::Opening) {
                TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ActuatorContainmentAction::HoldOpen_DoNotAutoClose),
                                        static_cast<uint8_t>(got.gateS1Action));
            }
        }

        // 4. S1/S2 mechanical interlock invariant: whenever S1 is NOT confirmed Closed, S2 (if ready) MUST be InterlockLocked!
        if (!guideReady) {
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ActuatorContainmentAction::ReportRouteLost_ManualInspect),
                                    static_cast<uint8_t>(got.guideS2Action));
            TEST_ASSERT_TRUE(got.requiresManualInspection);
        } else if (gateLost || gateState != GateState::Closed ||
                   effState == SystemState::ReleasingFruit || effState == SystemState::WaitingSettle ||
                   effState == SystemState::ClosingGate ||
                   (effState == SystemState::Fault && commandedOpen && gateState != GateState::Closed)) {
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ActuatorContainmentAction::HoldTarget_InterlockLocked),
                                    static_cast<uint8_t>(got.guideS2Action));
        }

        // 5. Option A Wire cleanup invariant: ONLY allowed when holdAllowsWire && (Measuring || Fault) &&
        //    gate confirmed Closed && both actuators ready && NO hardware/sensor/actuator/timing/interlock fault!
        const bool wireDisallowedCode =
            code == FailureCode::SensorInitFailed || code == FailureCode::ColorSensorBusFault ||
            code == FailureCode::CleanupFailed || code == FailureCode::UltrasonicEchoFault ||
            code == FailureCode::AmbiguousPresence || code == FailureCode::ActuatorCommandFailed ||
            code == FailureCode::ActuatorRouteLost || code == FailureCode::TimingOverrun ||
            code == FailureCode::InterlockViolation;
        const bool expectedWireOk =
            holdAllowsWire &&
            (effState == SystemState::Measuring || effState == SystemState::Fault) &&
            !gateLost && guideReady && gateState == GateState::Closed &&
            !wireDisallowedCode;
        TEST_ASSERT_EQUAL(expectedWireOk, got.allowWireCleanup);

        // 6. SafetyFault & SuspectedObstruction MUST require manual inspection and explicit rehome.
        if (fc == FailureClass::SafetyFault || fc == FailureClass::SuspectedObstruction) {
            TEST_ASSERT_TRUE(got.requiresManualInspection);
            TEST_ASSERT_TRUE(got.requiresExplicitRehome);
        }
    }

    static uint16_t expectedRecoveryUnmetMask(const RecoveryRequestInput& req,
                                              bool initialized,
                                              bool faultLatched,
                                              bool timingOverrunLatched,
                                              FailureCode activeCode = FailureCode::None,
                                              SystemState faultSourceState = SystemState::Uninitialized) {
        uint16_t mask = kRecoveryUnmetNone;
        if (!initialized) {
            mask |= kRecoveryUnmetNotInitialized;
            return mask;
        }

        const auto& c = req.current;
        const auto& h = c.health;
        const bool stateOk =
            c.sorterState == SystemState::Uninitialized ||
            c.sorterState == SystemState::Hold ||
            c.sorterState == SystemState::Fault;

        const bool activeHwOrSensorFault =
            h.hardwareFaultPinActive ||
            h.guideFaultActive ||
            h.cleanupFailed ||
            h.lastColorError == ColorSensorError::NotInitialized ||
            h.lastColorError == ColorSensorError::DeviceNotFound ||
            h.lastColorError == ColorSensorError::ReadFailed ||
            h.lastSizeError == SizeSensorError::NotInitialized ||
            h.lastAcquisitionError == AcquisitionError::ColorReadFailed ||
            h.lastAcquisitionError == AcquisitionError::SizeReadFailed ||
            h.lastAcquisitionError == AcquisitionError::TimingViolation ||
            h.lastAcquisitionError == AcquisitionError::DeadlineExceeded ||
            h.lastAcquisitionError == AcquisitionError::InterlockLost;

        if (!stateOk || (faultLatched && !req.localOperatorRecoveryAck) || activeHwOrSensorFault) {
            mask |= kRecoveryUnmetFaultNotAcknowledged;
        }

        if (!h.colorSensorReady || !h.sizeSensorReady || c.acquisitionActive || !h.presenceDrained ||
            h.cleanupFailed ||
            h.lastColorError == ColorSensorError::NotInitialized ||
            h.lastColorError == ColorSensorError::DeviceNotFound ||
            h.lastSizeError == SizeSensorError::NotInitialized) {
            mask |= kRecoveryUnmetSensorNotReady;
        }

        const bool validGate = static_cast<uint8_t>(c.gateState) <= static_cast<uint8_t>(GateState::Held);
        const bool gateOk = validGate && c.gateState != GateState::Fault &&
                            (c.gateState == GateState::Detached || c.gateReady);
        const bool coldGuideOk =
            !h.guideFaultActive && c.gateState == GateState::Detached &&
            (c.sorterState == SystemState::Uninitialized ||
             (c.sorterState == SystemState::Fault && faultSourceState == SystemState::Uninitialized)) &&
            activeCode != FailureCode::ActuatorRouteLost &&
            activeCode != FailureCode::ActuatorCommandFailed;
        const bool guideOk = !h.guideFaultActive && (c.guideReady || coldGuideOk);
        if (h.hardwareFaultPinActive || !gateOk || !guideOk || c.gateMoving || c.guideMoving) {
            mask |= kRecoveryUnmetActuatorNotReady;
        }

        if (!h.calibrationReady ||
            h.lastColorError == ColorSensorError::InvalidCalibration ||
            h.lastAcquisitionError == AcquisitionError::InvalidProfile ||
            h.lastAcquisitionError == AcquisitionError::ProfileNotAllowed ||
            h.lastAcquisitionError == AcquisitionError::InvalidBinding) {
            mask |= kRecoveryUnmetCalibrationNotReady;
        }

        if (!h.modelReady || h.lastClassifierError == classification::ClassifierError::ModelNotReady) {
            mask |= kRecoveryUnmetModelNotReady;
        }

        const bool chamberEmptyLive =
            c.presence.liveEvidence &&
            c.presence.state == PresenceState::Empty &&
            c.presence.lastEcho == PresenceEcho::EmptyRange;
        if (!h.gatePathClear || !h.downstreamClear || !chamberEmptyLive) {
            mask |= kRecoveryUnmetClearanceNotConfirmed;
        }

        if (!req.localOperatorRecoveryAck || !req.localRehomeAuthorized || h.localStopRequested) {
            mask |= kRecoveryUnmetLocalOperatorAuth;
        }

        const bool timingGateMismatch = h.productionArmed && !h.productionTimingGateClosed;
        if (h.timingOverrunObserved || timingGateMismatch ||
            (timingOverrunLatched && !req.localOperatorRecoveryAck)) {
            mask |= kRecoveryUnmetTimingInvalid;
        }

        if (c.hasPendingOutcome) {
            mask |= kRecoveryUnmetPendingOutcome;
        }

        if (c.staleCycleActive) {
            mask |= kRecoveryUnmetStaleCycle;
        }

        return mask;
    }
};

}  // namespace fault_test
