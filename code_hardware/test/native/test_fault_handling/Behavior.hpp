#pragma once

#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>
#include <cstdint>
#include <cstring>
#include <unity.h>

#include "Oracle.hpp"
#include "hardware/Display.hpp"

namespace fault_test {

inline void test_config_validation_and_disarmed_boot_defaults() {
    FaultSupervisorConfig good{};
    TEST_ASSERT_TRUE(validateJamDetectionPolicy(good.jamPolicy));
    TEST_ASSERT_TRUE(validateFaultSupervisorConfig(good));

    // Reject zero / overflow / > 4000 us Option A budget / invalid streak limits.
    {
        auto bad = good;
        bad.jamPolicy.missingExitWindowMs = 0u;
        TEST_ASSERT_FALSE(validateFaultSupervisorConfig(bad));
    }
    {
        auto bad = good;
        bad.jamPolicy.persistentPresenceWindowMs = 0x80000000u;
        TEST_ASSERT_FALSE(validateFaultSupervisorConfig(bad));
    }
    {
        auto bad = good;
        bad.jamPolicy.gateClosureObstructionWindowMs = 0x80000000u;
        TEST_ASSERT_FALSE(validateFaultSupervisorConfig(bad));
    }
    {
        auto bad = good;
        bad.jamPolicy.motionStagnationWindowMs = 0u;
        TEST_ASSERT_FALSE(validateFaultSupervisorConfig(bad));
    }
    {
        auto bad = good;
        bad.jamPolicy.clearanceObstructionWindowMs = 0u;
        TEST_ASSERT_FALSE(validateFaultSupervisorConfig(bad));
    }
    {
        auto bad = good;
        bad.jamPolicy.ambiguousEchoStreakLimit = 0u;
        TEST_ASSERT_FALSE(validateFaultSupervisorConfig(bad));
    }
    {
        auto bad = good;
        bad.jamPolicy.ambiguousEchoStreakLimit = kMaxAmbiguousEchoStreakLimit + 1u;
        TEST_ASSERT_FALSE(validateFaultSupervisorConfig(bad));
    }
    {
        auto bad = good;
        bad.maxTickDurationUs = 0u;
        TEST_ASSERT_FALSE(validateFaultSupervisorConfig(bad));
    }
    {
        // Option A strict healthy budget: MUST NOT accept 4001 us or 8000 us fault allowance.
        auto bad = good;
        bad.maxTickDurationUs = config::SystemConfig::kHealthyTickUs + 1u;
        TEST_ASSERT_FALSE(validateFaultSupervisorConfig(bad));
    }

    FaultSupervisor sup;
    TEST_ASSERT_FALSE(sup.isInitialized());
    TEST_ASSERT_TRUE(sup.isDisarmed());

    auto badCfg = good;
    badCfg.maxTickDurationUs = config::SystemConfig::kHeldColorFaultTickUs;
    TEST_ASSERT_EQUAL(FaultSupervisorError::InvalidConfig, sup.begin(badCfg));
    TEST_ASSERT_FALSE(sup.isInitialized());

    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin(good));
    TEST_ASSERT_TRUE(sup.isInitialized());
    TEST_ASSERT_TRUE(sup.isDisarmed());
    TEST_ASSERT_FALSE(sup.hasLatchedFault());
    TEST_ASSERT_FALSE(sup.isRehomeAuthorized());

    const auto snap = sup.snapshot();
    ReferenceSafetyOracle::assertBomAndSafetyInvariants(snap);
    TEST_ASSERT_TRUE(snap.disarmed);
    TEST_ASSERT_EQUAL(FailureClass::None, snap.activeClass);
    TEST_ASSERT_EQUAL(FailureCode::None, snap.activeCode);
    TEST_ASSERT_EQUAL(JamInferenceKind::None, snap.activeJam);
    TEST_ASSERT_TRUE(std::strlen(failureClassToString(FailureClass::SafetyFault)) > 0u);
    TEST_ASSERT_TRUE(std::strlen(failureCodeToString(FailureCode::MissingConfirmedExitJam)) > 0u);
    TEST_ASSERT_TRUE(std::strlen(jamInferenceToString(JamInferenceKind::MissingConfirmedExit)) > 0u);
}

inline void test_all_21_failure_modes_classification_and_isolation() {
    auto runSingle = [](auto mutateFn, FailureClass expectedClass, FailureCode expectedCode,
                        bool expectHalts, bool expectLatched, bool expectInferredJam,
                        SystemState state = SystemState::Idle) {
        FaultSupervisor sup;
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin());
        auto in = makeHealthyInput(1000u, state);
        mutateFn(sup, in);
        const auto res = sup.observeTick(in);
        const auto snap = sup.snapshot();
        ReferenceSafetyOracle::assertBomAndSafetyInvariants(snap);
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, res.error);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(expectedClass), static_cast<uint8_t>(snap.activeClass));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(expectedCode), static_cast<uint8_t>(snap.activeCode));
        TEST_ASSERT_EQUAL(expectHalts, snap.haltsLocalSorting);
        TEST_ASSERT_EQUAL(expectLatched, snap.faultLatched);
        TEST_ASSERT_EQUAL(expectInferredJam, snap.inferredJam);
    };

    // 1. Sensor initialization failure (TCS34725 / HC-SR04)
    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.health.colorSensorReady = false;
        in.health.lastColorError = ColorSensorError::NotInitialized;
    }, FailureClass::SafetyFault, FailureCode::SensorInitFailed, true, true, false);

    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.health.sizeSensorReady = false;
        in.health.lastSizeError = SizeSensorError::NotInitialized;
    }, FailureClass::SafetyFault, FailureCode::SensorInitFailed, true, true, false);

    // 2. I2C NACK, timeout, invalid exposure, cleanup failure
    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.health.lastColorError = ColorSensorError::ReadFailed;
    }, FailureClass::SafetyFault, FailureCode::ColorSensorBusFault, true, true, false, SystemState::Measuring);

    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.health.cleanupFailed = true;
    }, FailureClass::SafetyFault, FailureCode::CleanupFailed, true, true, false, SystemState::Fault);

    // 3. Ultrasonic timeout, invalid/stale echo, ambiguous presence streak (per distinct ping!)
    {
        FaultSupervisor sup;
        FaultSupervisorConfig cfg{};
        cfg.jamPolicy.ambiguousEchoStreakLimit = 3u;
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin(cfg));
        auto in = makeHealthyInput(1000u, SystemState::Idle);
        in.presence = {PresenceState::Unknown, 0u, PresenceEcho::Ambiguous, false, false};
        in.presencePingId = 1u;
        sup.observeTick(in);
        TEST_ASSERT_FALSE(sup.hasLatchedFault());
        in.nowMs += 70u;
        in.presencePingId = 2u;
        sup.observeTick(in);
        TEST_ASSERT_FALSE(sup.hasLatchedFault());
        in.nowMs += 70u;
        in.presencePingId = 3u;
        sup.observeTick(in);
        TEST_ASSERT_TRUE(sup.hasLatchedFault());
        TEST_ASSERT_EQUAL(FailureClass::SafetyFault, sup.snapshot().activeClass);
        TEST_ASSERT_EQUAL(FailureCode::AmbiguousPresence, sup.snapshot().activeCode);
        TEST_ASSERT_FALSE(sup.snapshot().inferredJam);
    }

    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.health.lastSizeError = SizeSensorError::EchoTimeout;
        in.health.lastAcquisitionError = AcquisitionError::SizeReadFailed;
    }, FailureClass::SafetyFault, FailureCode::UltrasonicEchoFault, true, true, false, SystemState::Measuring);

    // 4. Invalid calibration
    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.health.calibrationReady = false;
    }, FailureClass::SafetyFault, FailureCode::InvalidCalibration, true, true, false, SystemState::Measuring);

    // 5. Invalid measurement
    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.health.lastColorError = ColorSensorError::Saturated;
        in.health.lastAcquisitionError = AcquisitionError::InvalidColor;
    }, FailureClass::InvalidFruitOrMeasurement, FailureCode::InvalidMeasurement, false, false, false, SystemState::Measuring);

    // 6. Classification failure / Unknown
    {
        FaultSupervisor sup;
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin());
        const auto ev = makeEventRecord(1u, 1100u, CycleDisposition::Rejected, CycleReason::Classification,
                                        MaturityCategory::Unknown, SizeCategory::Unknown, false, false);
        sup.observeOutcomeRecord(ev);
        const auto snap = sup.snapshot();
        ReferenceSafetyOracle::assertBomAndSafetyInvariants(snap);
        TEST_ASSERT_EQUAL(FailureClass::InvalidFruitOrMeasurement, snap.activeClass);
        TEST_ASSERT_EQUAL(FailureCode::ClassificationRejected, snap.activeCode);
        TEST_ASSERT_FALSE(snap.faultLatched);
        TEST_ASSERT_EQUAL_UINT32(1u, snap.rejectionCount);
    }

    // 7. ModelNotReady (latches fault during active Classifying per 001-plan.md, non-latching in Idle)
    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.health.modelReady = false;
        in.health.lastClassifierError = classification::ClassifierError::ModelNotReady;
    }, FailureClass::InvalidFruitOrMeasurement, FailureCode::ModelNotReady, true, true, false, SystemState::Classifying);

    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.health.modelReady = false;
        in.health.lastClassifierError = classification::ClassifierError::ModelNotReady;
    }, FailureClass::InvalidFruitOrMeasurement, FailureCode::ModelNotReady, true, false, false, SystemState::Idle);

    // 8. Actuator attach/command failure
    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.gateState = GateState::Fault;
        in.gateReady = false;
    }, FailureClass::SafetyFault, FailureCode::ActuatorCommandFailed, true, true, false, SystemState::ReleasingFruit);

    // 9. Actuator readiness / route loss
    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.guideReady = false;
    }, FailureClass::SafetyFault, FailureCode::ActuatorRouteLost, true, true, false, SystemState::PositioningGuide);

    // 10. Timing overrun
    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.health.timingOverrunObserved = true;
    }, FailureClass::SafetyFault, FailureCode::TimingOverrun, true, true, false, SystemState::Measuring);

    // 11. Acquisition deadline
    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.health.lastAcquisitionError = AcquisitionError::DeadlineExceeded;
    }, FailureClass::SafetyFault, FailureCode::AcquisitionDeadlineExceeded, true, true, false, SystemState::Measuring);

    // 12. Motion deadline stagnation (inferred jam)
    {
        FaultSupervisor sup;
        FaultSupervisorConfig cfg{};
        cfg.jamPolicy.motionStagnationWindowMs = 500u;
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin(cfg));
        auto in = makeHealthyInput(1000u, SystemState::PositioningGuide);
        in.guideMoving = true;
        sup.observeTick(in);
        in.nowMs = 1500u;
        sup.observeTick(in);
        TEST_ASSERT_TRUE(sup.hasLatchedFault());
        TEST_ASSERT_EQUAL(FailureClass::SuspectedObstruction, sup.snapshot().activeClass);
        TEST_ASSERT_EQUAL(FailureCode::MotionDeadlineStagnation, sup.snapshot().activeCode);
        TEST_ASSERT_EQUAL(JamInferenceKind::MotionDeadlineStagnation, sup.snapshot().activeJam);
        TEST_ASSERT_TRUE(sup.snapshot().inferredJam);
    }

    // 13. Release timeout / Missing confirmed exit jam
    {
        FaultSupervisor sup;
        FaultSupervisorConfig cfg{};
        cfg.jamPolicy.missingExitWindowMs = 1200u;
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin(cfg));
        auto in = makeHealthyInput(1000u, SystemState::WaitingSettle);
        in.gateState = GateState::Open;
        in.presence = {PresenceState::AwaitingExit, 1u, PresenceEcho::FruitRange, true, false};
        sup.observeTick(in);
        in.nowMs = 2200u;
        sup.observeTick(in);
        TEST_ASSERT_TRUE(sup.hasLatchedFault());
        TEST_ASSERT_EQUAL(FailureClass::SuspectedObstruction, sup.snapshot().activeClass);
        TEST_ASSERT_EQUAL(FailureCode::MissingConfirmedExitJam, sup.snapshot().activeCode);
        TEST_ASSERT_EQUAL(JamInferenceKind::MissingConfirmedExit, sup.snapshot().activeJam);
        TEST_ASSERT_TRUE(sup.snapshot().inferredJam);
    }

    // 14. Gate path clearance failure (in GuideSettling -> SafetyFault; in ClosingGate -> GateClosureObstructionJam)
    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.health.gatePathClear = false;
    }, FailureClass::SafetyFault, FailureCode::GateClearanceLost, true, true, false, SystemState::GuideSettling);

    // 15. Downstream clearance failure
    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.health.downstreamClear = false;
    }, FailureClass::SafetyFault, FailureCode::DownstreamClearanceLost, true, true, false, SystemState::PositioningGuide);

    // 16. Unexpected chamber arrival / empty / startup occupied
    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.presence = {PresenceState::Occupied, 2u, PresenceEcho::FruitRange, true, false};
    }, FailureClass::SuspectedObstruction, FailureCode::UnexpectedChamberArrival, true, true, false, SystemState::ReturningGuide);

    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.presence = {PresenceState::Empty, 1u, PresenceEcho::EmptyRange, true, true};
    }, FailureClass::InvalidFruitOrMeasurement, FailureCode::UnexpectedChamberEmpty, false, false, false, SystemState::GuideSettling);

    {
        FaultSupervisor sup;
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin());
        const auto ev = makeEventRecord(1u, 1200u, CycleDisposition::Rejected, CycleReason::StartupOccupied,
                                        MaturityCategory::Unknown, SizeCategory::Unknown, false, false);
        sup.observeOutcomeRecord(ev);
        TEST_ASSERT_EQUAL(FailureClass::RecoverableOperational, sup.snapshot().activeClass);
        TEST_ASSERT_EQUAL(FailureCode::StartupChamberOccupied, sup.snapshot().activeCode);
        TEST_ASSERT_FALSE(sup.snapshot().faultLatched);
    }

    // 17. Local and remote stop
    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.health.localStopRequested = true;
    }, FailureClass::RecoverableOperational, FailureCode::LocalStopRequested, true, false, false, SystemState::Idle);

    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.remotePaused = true;
    }, FailureClass::RecoverableOperational, FailureCode::RemoteStopRequested, true, false, false, SystemState::Idle);

    // 18. Network failure — NEVER halts local sorting!
    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.health.wifiConnected = false;
        in.health.blynkConnected = false;
        in.health.lastBlynkFailure = BlynkFailureReason::WifiUnavailable;
    }, FailureClass::CommunicationFailure, FailureCode::NetworkUnavailable, false, false, false, SystemState::Idle);

    // 19. Serial output failure — NEVER halts local sorting!
    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.health.serialBackpressureActive = true;
        in.health.lastSerialLogError = EventLogError::SinkUnavailable;
    }, FailureClass::CommunicationFailure, FailureCode::SerialOutputUnavailable, false, false, false, SystemState::Idle);

    // 20. Offline queue overflow — NEVER halts local sorting!
    runSingle([](FaultSupervisor&, FaultObservationInput& in) {
        in.health.offlineQueueOverflow = true;
        in.health.offlineQueueOccupancy = 64u;
    }, FailureClass::CommunicationFailure, FailureCode::OfflineQueueOverflow, false, false, false, SystemState::Idle);

    // 21. Restart / reset returns strictly DISARMED.
    {
        FaultSupervisor sup;
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin());
        sup.reset();
        TEST_ASSERT_FALSE(sup.isInitialized());
        TEST_ASSERT_TRUE(sup.isDisarmed());
        TEST_ASSERT_FALSE(sup.hasLatchedFault());
    }
}

inline void test_exhaustive_15_state_containment_policy_and_wire_contract() {
    const SystemState states[15] = {
        SystemState::Uninitialized, SystemState::Idle, SystemState::FruitDetected,
        SystemState::Measuring, SystemState::Classifying, SystemState::PositioningGuide,
        SystemState::ReleasingFruit, SystemState::WaitingSettle, SystemState::LoggingAndReset,
        SystemState::Fault, SystemState::GuideSettling, SystemState::ClosingGate,
        SystemState::WaitingClearance, SystemState::ReturningGuide, SystemState::Hold
    };
    const FailureClass classes[4] = {
        FailureClass::None, FailureClass::InvalidFruitOrMeasurement,
        FailureClass::SuspectedObstruction, FailureClass::SafetyFault
    };
    const FailureCode codes[5] = {
        FailureCode::None, FailureCode::ColorSensorBusFault,
        FailureCode::ActuatorRouteLost, FailureCode::MissingConfirmedExitJam,
        FailureCode::LocalStopRequested
    };
    const GateState gateStates[7] = {
        GateState::Detached, GateState::Closed, GateState::Opening, GateState::Open,
        GateState::Closing, GateState::Fault, GateState::Held
    };

    uint32_t checked = 0u;
    for (SystemState st : states) {
        for (FailureClass fc : classes) {
            for (FailureCode code : codes) {
                for (GateState gs : gateStates) {
                    for (int gateR = 0; gateR <= 1; ++gateR) {
                        for (int guideR = 0; guideR <= 1; ++guideR) {
                            for (int holdW = 0; holdW <= 1; ++holdW) {
                                const bool cmdOpen = (st == SystemState::ReleasingFruit ||
                                                      st == SystemState::WaitingSettle ||
                                                      gs == GateState::Open);
                                const bool ex = (st == SystemState::ClosingGate ||
                                                 st == SystemState::WaitingClearance ||
                                                 st == SystemState::ReturningGuide ||
                                                 st == SystemState::LoggingAndReset);
                                const auto got = evaluateStateContainment(
                                    st, fc, code, gs, gateR != 0, guideR != 0, cmdOpen, ex, holdW != 0);
                                ReferenceSafetyOracle::assertContainmentSafetyInvariants(
                                    got, st, fc, code, gs, gateR != 0, guideR != 0, cmdOpen, holdW != 0);
                                ++checked;
                            }
                        }
                    }
                }
            }
        }
    }
    TEST_ASSERT_EQUAL_UINT32(15u * 4u * 5u * 7u * 8u, checked);  // 16,800 exhaustive containment cases across all 7 GateStates!
}

inline void test_suspected_jam_all_five_modes_bounded_windows_and_no_auto_cycling() {
    FaultSupervisorConfig cfg{};
    cfg.jamPolicy.missingExitWindowMs = 1000u;
    cfg.jamPolicy.persistentPresenceWindowMs = 2000u;
    cfg.jamPolicy.gateClosureObstructionWindowMs = 150u;
    cfg.jamPolicy.motionStagnationWindowMs = 600u;
    cfg.jamPolicy.clearanceObstructionWindowMs = 500u;

    // 1. MissingConfirmedExit: exact boundary 999 ms (no jam) vs 1000 ms (jam latched)
    {
        FaultSupervisor sup;
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin(cfg));
        auto in = makeHealthyInput(10'000u, SystemState::WaitingSettle);
        in.gateState = GateState::Open;
        in.presence = {PresenceState::AwaitingExit, 5u, PresenceEcho::FruitRange, true, false};
        sup.observeTick(in);
        in.nowMs = 10'999u;
        sup.observeTick(in);
        TEST_ASSERT_FALSE(sup.hasLatchedFault());
        TEST_ASSERT_FALSE(sup.snapshot().inferredJam);

        in.nowMs = 11'000u;
        const auto res = sup.observeTick(in);
        TEST_ASSERT_TRUE(res.newlyLatchedFault);
        TEST_ASSERT_TRUE(res.newlyInferredJam);
        TEST_ASSERT_TRUE(sup.hasLatchedFault());
        TEST_ASSERT_EQUAL(JamInferenceKind::MissingConfirmedExit, sup.snapshot().activeJam);
        TEST_ASSERT_EQUAL(ActuatorContainmentAction::HoldOpen_DoNotAutoClose,
                          sup.snapshot().containment.gateS1Action);
        TEST_ASSERT_EQUAL(ActuatorContainmentAction::HoldTarget_InterlockLocked,
                          sup.snapshot().containment.guideS2Action);
        TEST_ASSERT_FALSE(sup.snapshot().containment.allowAutoClearCycling);
        // Raw observation explicitly preserved separate from inference.
        TEST_ASSERT_EQUAL(PresenceState::AwaitingExit, sup.snapshot().lastObservedPresence);
        TEST_ASSERT_TRUE(sup.snapshot().lastObservedEcho.has_value());
        TEST_ASSERT_EQUAL(PresenceEcho::FruitRange, *sup.snapshot().lastObservedEcho);
    }

    // 2. PersistentChamberOccupancy: 1999 ms (no jam) vs 2000 ms (jam latched)
    {
        FaultSupervisor sup;
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin(cfg));
        auto in = makeHealthyInput(5'000u, SystemState::Idle);
        in.presence = {PresenceState::Occupied, 1u, PresenceEcho::FruitRange, true, false};
        sup.observeTick(in);
        in.nowMs = 6'999u;
        sup.observeTick(in);
        TEST_ASSERT_FALSE(sup.hasLatchedFault());
        in.nowMs = 7'000u;
        sup.observeTick(in);
        TEST_ASSERT_TRUE(sup.hasLatchedFault());
        TEST_ASSERT_EQUAL(JamInferenceKind::PersistentChamberOccupancy, sup.snapshot().activeJam);
        TEST_ASSERT_EQUAL(FailureCode::PersistentChamberOccupancyJam, sup.snapshot().activeCode);
        TEST_ASSERT_EQUAL(ActuatorContainmentAction::HoldClosedCommand,
                          sup.snapshot().containment.gateS1Action);
    }

    // 3. GateClosureObstruction: 149 ms (no jam yet) vs 150 ms (jam latched, abort close!)
    {
        FaultSupervisor sup;
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin(cfg));
        auto in = makeHealthyInput(8'000u, SystemState::ClosingGate);
        in.gateState = GateState::Closing;
        in.gateMoving = true;
        in.presence = {PresenceState::Occupied, 2u, PresenceEcho::FruitRange, true, false};
        sup.observeTick(in);
        in.nowMs = 8'149u;
        sup.observeTick(in);
        TEST_ASSERT_FALSE(sup.hasLatchedFault());
        in.nowMs = 8'150u;
        sup.observeTick(in);
        TEST_ASSERT_TRUE(sup.hasLatchedFault());
        TEST_ASSERT_EQUAL(JamInferenceKind::GateClosureObstruction, sup.snapshot().activeJam);
        TEST_ASSERT_EQUAL(FailureCode::GateClosureObstructionJam, sup.snapshot().activeCode);
        TEST_ASSERT_EQUAL(ActuatorContainmentAction::HoldCommand_AbortClose,
                          sup.snapshot().containment.gateS1Action);
        TEST_ASSERT_EQUAL(ActuatorContainmentAction::HoldTarget_InterlockLocked,
                          sup.snapshot().containment.guideS2Action);
    }

    // 4. MotionDeadlineStagnation: 599 ms (no jam) vs 600 ms (jam latched)
    {
        FaultSupervisor sup;
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin(cfg));
        auto in = makeHealthyInput(3'000u, SystemState::ReturningGuide);
        in.guideMoving = true;
        sup.observeTick(in);
        in.nowMs = 3'599u;
        sup.observeTick(in);
        TEST_ASSERT_FALSE(sup.hasLatchedFault());
        in.nowMs = 3'600u;
        sup.observeTick(in);
        TEST_ASSERT_TRUE(sup.hasLatchedFault());
        TEST_ASSERT_EQUAL(JamInferenceKind::MotionDeadlineStagnation, sup.snapshot().activeJam);
        TEST_ASSERT_EQUAL(FailureCode::MotionDeadlineStagnation, sup.snapshot().activeCode);
    }

    // 5. PostExitClearanceObstruction: 499 ms (no jam) vs 500 ms (jam latched)
    {
        FaultSupervisor sup;
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin(cfg));
        auto in = makeHealthyInput(4'000u, SystemState::WaitingClearance);
        in.presence = {PresenceState::Unknown, 0u, PresenceEcho::Ambiguous, false, false};
        sup.observeTick(in);
        in.nowMs = 4'499u;
        sup.observeTick(in);
        TEST_ASSERT_FALSE(sup.hasLatchedFault());
        in.nowMs = 4'500u;
        sup.observeTick(in);
        TEST_ASSERT_TRUE(sup.hasLatchedFault());
        TEST_ASSERT_EQUAL(JamInferenceKind::PostExitClearanceObstruction, sup.snapshot().activeJam);
        TEST_ASSERT_EQUAL(FailureCode::PostExitClearanceObstructionJam, sup.snapshot().activeCode);
        TEST_ASSERT_EQUAL(ActuatorContainmentAction::HoldClosedCommand,
                          sup.snapshot().containment.gateS1Action);
    }
}

inline void test_uint32_timer_rollover_across_dwell_and_jam_windows() {
    FaultSupervisor sup;
    FaultSupervisorConfig cfg{};
    cfg.jamPolicy.missingExitWindowMs = 1'000u;
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin(cfg));

    VirtualClock clk;
    clk.nowUs = 0xFFFFFF00ULL;  // Near 32-bit micros() wraparound
    clk.advanceOnUs = true;
    clk.tickCostUs = 500u;
    auto clkPort = clk.port();

    auto in = makeHealthyInput(0xFFFFFE00u, SystemState::WaitingSettle);  // 512 ms before uint32_t ms wrap
    in.gateState = GateState::Open;
    in.presence = {PresenceState::AwaitingExit, 7u, PresenceEcho::FruitRange, true, false};

    auto res = sup.observeTick(in, &clkPort);
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, res.error);
    TEST_ASSERT_FALSE(res.timingOverrun);
    TEST_ASSERT_EQUAL_UINT32(500u, res.elapsedUs);

    // Advance 999 ms across UINT32_MAX rollover: 0xFFFFFE00 + 999 = 487
    in.nowMs = 487u;
    res = sup.observeTick(in, &clkPort);
    TEST_ASSERT_FALSE(sup.hasLatchedFault());
    TEST_ASSERT_EQUAL_UINT32(999u, sup.snapshot().currentStateDwellMs);

    // Advance 1 more ms -> exact 1000 ms across rollover -> jam MUST fire!
    in.nowMs = 488u;
    res = sup.observeTick(in, &clkPort);
    TEST_ASSERT_TRUE(res.newlyInferredJam);
    TEST_ASSERT_TRUE(sup.hasLatchedFault());
    TEST_ASSERT_EQUAL(JamInferenceKind::MissingConfirmedExit, sup.snapshot().activeJam);
    TEST_ASSERT_EQUAL_UINT32(1000u, sup.snapshot().currentStateDwellMs);
}

inline void test_simultaneous_failure_priority_sensor_stop_comm_and_jam() {
    // 1. Sensor failure + local stop simultaneously -> SafetyFault MUST outrank RecoverableOperational!
    {
        FaultSupervisor sup;
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin());
        auto in = makeHealthyInput(1000u, SystemState::Measuring);
        in.health.localStopRequested = true;
        in.health.lastColorError = ColorSensorError::ReadFailed;
        in.health.wifiConnected = false;
        in.health.offlineQueueOverflow = true;
        sup.observeTick(in);
        const auto snap = sup.snapshot();
        ReferenceSafetyOracle::assertBomAndSafetyInvariants(snap);
        TEST_ASSERT_TRUE(snap.faultLatched);
        TEST_ASSERT_TRUE(snap.hardwareFaultLatched);
        TEST_ASSERT_EQUAL(FailureClass::SafetyFault, snap.activeClass);
        TEST_ASSERT_EQUAL(FailureCode::ColorSensorBusFault, snap.activeCode);
        // Communication diagnostics STILL accurately tracked alongside safety fault.
        TEST_ASSERT_TRUE(snap.communicationDegraded);
        TEST_ASSERT_TRUE(snap.networkUnavailable);
        TEST_ASSERT_TRUE(snap.offlineQueueOverflow);
    }

    // 2. Suspected jam + offline queue overflow + Serial backpressure -> SuspectedObstruction wins!
    {
        FaultSupervisor sup;
        FaultSupervisorConfig cfg{};
        cfg.jamPolicy.missingExitWindowMs = 500u;
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin(cfg));
        auto in = makeHealthyInput(1000u, SystemState::WaitingSettle);
        in.gateState = GateState::Open;
        in.presence = {PresenceState::AwaitingExit, 1u, PresenceEcho::FruitRange, true, false};
        in.health.offlineQueueOverflow = true;
        in.health.serialBackpressureActive = true;
        sup.observeTick(in);
        in.nowMs = 1500u;
        sup.observeTick(in);
        const auto snap = sup.snapshot();
        TEST_ASSERT_TRUE(snap.faultLatched);
        TEST_ASSERT_FALSE(snap.hardwareFaultLatched);  // Jam alone != electrical/bus hardware fault
        TEST_ASSERT_EQUAL(FailureClass::SuspectedObstruction, snap.activeClass);
        TEST_ASSERT_EQUAL(FailureCode::MissingConfirmedExitJam, snap.activeCode);
        TEST_ASSERT_TRUE(snap.offlineQueueOverflow);
        TEST_ASSERT_TRUE(snap.serialBackpressureActive);

        // Subsequent SafetyFault upgrades latched fault to SafetyFault + hardwareFaultLatched!
        in.nowMs = 1550u;
        in.gateState = GateState::Fault;
        in.gateReady = false;
        sup.observeTick(in);
        TEST_ASSERT_EQUAL(FailureClass::SafetyFault, sup.snapshot().activeClass);
        TEST_ASSERT_EQUAL(FailureCode::ActuatorCommandFailed, sup.snapshot().activeCode);
        TEST_ASSERT_TRUE(sup.snapshot().hardwareFaultLatched);
    }
}

inline void test_exhaustive_1024_recovery_precondition_combinations() {
    FaultSupervisor sup;
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin());

    // Latch a safety fault first so faultConditionCleared is actively exercised.
    auto bad = makeHealthyInput(1000u, SystemState::Measuring);
    bad.health.lastColorError = ColorSensorError::ReadFailed;
    sup.observeTick(bad);
    TEST_ASSERT_TRUE(sup.hasLatchedFault());

    // Exhaustive 2^10 = 1,024 combinations of all 10 independent preconditions!
    uint32_t allowedCount = 0u;
    for (uint32_t bits = 0u; bits < 1024u; ++bits) {
        RecoveryRequestInput req = makeValidRecoveryRequest(2000u);
        const bool bFaultClear = (bits & (1u << 0)) != 0u;
        const bool bSensors = (bits & (1u << 1)) != 0u;
        const bool bActuators = (bits & (1u << 2)) != 0u;
        const bool bCalib = (bits & (1u << 3)) != 0u;
        const bool bModel = (bits & (1u << 4)) != 0u;
        const bool bClearance = (bits & (1u << 5)) != 0u;
        const bool bLocalAuth = (bits & (1u << 6)) != 0u;
        const bool bTiming = (bits & (1u << 7)) != 0u;
        const bool bNoPending = (bits & (1u << 8)) != 0u;
        const bool bNoStale = (bits & (1u << 9)) != 0u;

        if (!bFaultClear) req.current.health.lastColorError = ColorSensorError::ReadFailed;
        if (!bSensors) req.current.health.sizeSensorReady = false;
        if (!bActuators) req.current.gateState = GateState::Fault;
        if (!bCalib) req.current.health.calibrationReady = false;
        if (!bModel) req.current.health.modelReady = false;
        if (!bClearance) req.current.health.downstreamClear = false;
        if (!bLocalAuth) req.localRehomeAuthorized = false;
        if (!bTiming) req.current.health.timingOverrunObserved = true;
        if (!bNoPending) req.current.hasPendingOutcome = true;
        if (!bNoStale) req.current.staleCycleActive = true;

        const auto rep = sup.evaluateRecovery(req);
        const uint16_t expectedMask = ReferenceSafetyOracle::expectedRecoveryUnmetMask(
            req, true, true, false);
        TEST_ASSERT_EQUAL_HEX16(expectedMask, rep.unmetMask);
        TEST_ASSERT_EQUAL(expectedMask == kRecoveryUnmetNone, rep.allowed);
        if (rep.allowed) {
            ++allowedCount;
            TEST_ASSERT_EQUAL_UINT32(0x3FFu, bits);
        }
    }
    TEST_ASSERT_EQUAL_UINT32(1u, allowedCount);

    // Also verify timingOverrunLatched == true requires localOperatorRecoveryAck to clear kRecoveryUnmetTimingInvalid!
    FaultSupervisor supT;
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, supT.begin());
    auto ov = makeHealthyInput(1000u, SystemState::Measuring);
    ov.health.timingOverrunObserved = true;
    supT.observeTick(ov);
    RecoveryRequestInput noAck = makeValidRecoveryRequest(1500u);
    noAck.localOperatorRecoveryAck = false;
    const auto repT = supT.evaluateRecovery(noAck);
    TEST_ASSERT_FALSE(repT.allowed);
    TEST_ASSERT_TRUE((repT.unmetMask & kRecoveryUnmetTimingInvalid) != 0u);
}

inline void test_recovery_remote_v4_bypass_blocked_and_single_shot_consumption() {
    FaultSupervisor sup;
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin());

    auto bad = makeHealthyInput(1000u, SystemState::PositioningGuide);
    bad.guideReady = false;
    sup.observeTick(bad);
    TEST_ASSERT_TRUE(sup.hasLatchedFault());

    // Remote V4=1 attempt WITHOUT local operator ack/rehome MUST be rejected and counted!
    RecoveryRequestInput remoteTry = makeValidRecoveryRequest(1500u);
    remoteTry.localOperatorRecoveryAck = false;
    remoteTry.localRehomeAuthorized = false;
    remoteTry.remoteAutoEnableRequested = true;

    for (int i = 0; i < 3; ++i) {
        const auto rep = sup.attemptRecovery(remoteTry);
        TEST_ASSERT_FALSE(rep.allowed);
        TEST_ASSERT_TRUE(rep.remoteBypassAttempted);
        TEST_ASSERT_TRUE((rep.unmetMask & kRecoveryUnmetLocalOperatorAuth) != 0u);
        TEST_ASSERT_TRUE((rep.unmetMask & kRecoveryUnmetFaultNotAcknowledged) != 0u);
        TEST_ASSERT_TRUE(sup.hasLatchedFault());
        TEST_ASSERT_FALSE(sup.isRehomeAuthorized());
    }
    TEST_ASSERT_EQUAL_UINT32(3u, sup.snapshot().remoteRecoveryBypassBlockedCount);
    TEST_ASSERT_EQUAL_UINT32(3u, sup.snapshot().recoveryRejectedCount);
    TEST_ASSERT_EQUAL_UINT32(0u, sup.snapshot().recoverySuccessCount);

    // Missing chamber empty confirmation STILL blocks even with local operator ack!
    RecoveryRequestInput occupiedTry = makeValidRecoveryRequest(1800u);
    occupiedTry.current.presence = {PresenceState::Occupied, 1u, PresenceEcho::FruitRange, true, false};
    {
        const auto rep = sup.attemptRecovery(occupiedTry);
        TEST_ASSERT_FALSE(rep.allowed);
        TEST_ASSERT_TRUE((rep.unmetMask & kRecoveryUnmetClearanceNotConfirmed) != 0u);
        TEST_ASSERT_TRUE(sup.hasLatchedFault());
    }

    // Attempting recovery with productionArmed=true while timing gate is OPEN MUST be rejected!
    RecoveryRequestInput openGateArmedTry = makeValidRecoveryRequest(1900u);
    openGateArmedTry.current.health.productionArmed = true;
    openGateArmedTry.current.health.productionTimingGateClosed = false;
    {
        const auto rep = sup.attemptRecovery(openGateArmedTry);
        TEST_ASSERT_FALSE(rep.allowed);
        TEST_ASSERT_TRUE((rep.unmetMask & kRecoveryUnmetTimingInvalid) != 0u);
        TEST_ASSERT_TRUE(sup.hasLatchedFault());
        TEST_ASSERT_TRUE(sup.isDisarmed());
    }

    // Valid full local recovery clears fault and grants single-shot rehome authorization.
    RecoveryRequestInput validReq = makeValidRecoveryRequest(2000u);
    {
        const auto rep = sup.attemptRecovery(validReq);
        TEST_ASSERT_TRUE(rep.allowed);
        TEST_ASSERT_EQUAL_HEX16(kRecoveryUnmetNone, rep.unmetMask);
        TEST_ASSERT_FALSE(sup.hasLatchedFault());
        TEST_ASSERT_TRUE(sup.isRehomeAuthorized());
        TEST_ASSERT_EQUAL_UINT32(1u, sup.snapshot().recoverySuccessCount);
    }

    // notifyRehomeStarted() consumes the single-shot authorization!
    sup.notifyRehomeStarted();
    TEST_ASSERT_FALSE(sup.isRehomeAuthorized());

    // Any new fault after recovery immediately revokes pending rehome auth if not yet consumed.
    const auto rep2 = sup.attemptRecovery(validReq);
    TEST_ASSERT_TRUE(rep2.allowed);
    TEST_ASSERT_TRUE(sup.isRehomeAuthorized());
    auto newFault = makeHealthyInput(2100u, SystemState::Idle);
    newFault.health.hardwareFaultPinActive = true;
    sup.observeTick(newFault);
    TEST_ASSERT_TRUE(sup.hasLatchedFault());
    TEST_ASSERT_FALSE(sup.isRehomeAuthorized());
}

inline void test_reset_and_restart_return_strictly_disarmed_and_clear_stale_state() {
    FaultSupervisor sup;
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin());

    // Arm through valid recovery when caller supplies productionArmed && productionTimingGateClosed.
    auto req = makeValidRecoveryRequest(1000u);
    req.current.health.productionTimingGateClosed = true;
    req.current.health.productionArmed = true;
    const auto rep = sup.attemptRecovery(req);
    TEST_ASSERT_TRUE(rep.allowed);
    TEST_ASSERT_FALSE(sup.isDisarmed());
    TEST_ASSERT_TRUE(sup.isRehomeAuthorized());

    // resetSession() preserves initialized_ but MUST return strictly DISARMED and clear rehome/latches!
    sup.resetSession();
    TEST_ASSERT_TRUE(sup.isInitialized());
    TEST_ASSERT_TRUE(sup.isDisarmed());
    TEST_ASSERT_FALSE(sup.isRehomeAuthorized());
    TEST_ASSERT_FALSE(sup.hasLatchedFault());
    auto in = makeHealthyInput(1500u, SystemState::Idle);
    in.health.productionTimingGateClosed = true;
    in.health.productionArmed = true;
    const auto gates = sup.buildLocalSafetyGates(in);
    TEST_ASSERT_FALSE(gates.productionArmed);  // Stays DISARMED until explicit local re-authorization!

    // Full reset() (power loss / restart) returns strictly DISARMED and Uninitialized.
    sup.reset();
    TEST_ASSERT_FALSE(sup.isInitialized());
    TEST_ASSERT_TRUE(sup.isDisarmed());
    TEST_ASSERT_FALSE(sup.isRehomeAuthorized());
}

inline void test_communication_failures_never_halt_local_sorting_or_clear_fault() {
    FaultSupervisor sup;
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin());

    // Prolonged offline + Serial backpressure + 64/64 queue overflow -> ZERO halt, ZERO fault!
    auto in = makeHealthyInput(1000u, SystemState::Idle);
    in.health.wifiConnected = false;
    in.health.ntpSynchronized = false;
    in.health.blynkConnected = false;
    in.health.lastBlynkFailure = BlynkFailureReason::ConnectionLost;
    in.health.serialBackpressureActive = true;
    in.health.lastSerialLogError = EventLogError::PartialWrite;
    in.health.offlineQueueOverflow = true;
    in.health.offlineQueueOccupancy = 64u;

    for (int i = 0; i < 20; ++i) {
        in.nowMs += 100u;
        const auto res = sup.observeTick(in);
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, res.error);
        TEST_ASSERT_FALSE(res.newlyLatchedFault);
        TEST_ASSERT_FALSE(sup.hasLatchedFault());
        TEST_ASSERT_FALSE(sup.snapshot().haltsLocalSorting);
        TEST_ASSERT_EQUAL(FailureClass::CommunicationFailure, sup.snapshot().activeClass);
        TEST_ASSERT_TRUE(sup.snapshot().communicationDegraded);
    }

    // Now latch a real safety fault, then simulate WiFi & Blynk reconnecting!
    in.nowMs += 100u;
    in.health.hardwareFaultPinActive = true;
    sup.observeTick(in);
    TEST_ASSERT_TRUE(sup.hasLatchedFault());

    in.nowMs += 100u;
    in.health.hardwareFaultPinActive = false;
    in.health.wifiConnected = true;
    in.health.ntpSynchronized = true;
    in.health.blynkConnected = true;
    in.health.lastBlynkFailure = BlynkFailureReason::None;
    in.health.serialBackpressureActive = false;
    in.health.offlineQueueOverflow = false;
    sup.observeTick(in);

    // Reconnect MUST NOT clear the latched fault!
    TEST_ASSERT_TRUE(sup.hasLatchedFault());
    TEST_ASSERT_TRUE(sup.snapshot().haltsLocalSorting);
    TEST_ASSERT_FALSE(sup.buildLocalSafetyGates(in).allowsAutoSorting());
}

inline void test_option_a_timing_overrun_detection_and_no_fault_allowance_claim() {
    FaultSupervisor sup;
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin());

    VirtualClock clk;
    clk.advanceOnUs = true;
    auto clkPort = clk.port();

    // Exact healthy boundary 4,000 us -> PASS
    clk.tickCostUs = config::SystemConfig::kHealthyTickUs;
    auto in = makeHealthyInput(1000u, SystemState::Measuring);
    in.measurementHoldAllowsWire = true;  // Even with held color phase active!
    auto res = sup.observeTick(in, &clkPort);
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, res.error);
    TEST_ASSERT_FALSE(res.timingOverrun);
    TEST_ASSERT_FALSE(sup.hasLatchedFault());

    // 4,001 us -> MUST report TimingOverrun and latch SafetyFault (NEVER claims 8,000 us allowance!)
    clk.tickCostUs = config::SystemConfig::kHealthyTickUs + 1u;
    in.nowMs = 1010u;
    res = sup.observeTick(in, &clkPort);
    TEST_ASSERT_EQUAL(FaultSupervisorError::TimingOverrun, res.error);
    TEST_ASSERT_TRUE(res.timingOverrun);
    TEST_ASSERT_TRUE(sup.hasLatchedFault());
    TEST_ASSERT_TRUE(sup.snapshot().hardwareFaultLatched);
    TEST_ASSERT_EQUAL(FailureCode::TimingOverrun, sup.snapshot().activeCode);
    TEST_ASSERT_EQUAL_UINT32(1u, sup.snapshot().timingOverrunCount);
}

inline void test_oled_projection_and_option_a_display_guard() {
    test_clock::virtualTime = true;
    test_clock::nowUs = 1'000'000ULL;
    Wire = {};
    test_oled::state = {};
    Wire.peripheral = [](const TwoWire::Exchange& req) -> TwoWire::Exchange {
        TwoWire::Exchange resp = req;
        resp.status = (req.address == config::HardwareConfig::kOledI2cAddress) ? 0u : 2u;
        return resp;
    };

    Display display;
    TEST_ASSERT_EQUAL(DisplayError::Ok, display.begin());

    FaultSupervisor sup;
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin());

    // Trigger MissingConfirmedExitJam
    FaultSupervisorConfig cfg{};
    cfg.jamPolicy.missingExitWindowMs = 500u;
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin(cfg));
    auto in = makeHealthyInput(1000u, SystemState::WaitingSettle);
    in.gateState = GateState::Open;
    in.presence = {PresenceState::AwaitingExit, 1u, PresenceEcho::FruitRange, true, false};
    sup.observeTick(in);
    in.nowMs = 1500u;
    sup.observeTick(in);

    char title[kOledStatusLineCap]{};
    char detail[kOledStatusLineCap]{};
    TEST_ASSERT_TRUE(sup.formatOledStatus(title, detail, false));
    TEST_ASSERT_TRUE(std::strlen(title) > 0u && std::strlen(title) <= 21u);
    TEST_ASSERT_TRUE(std::strlen(detail) > 0u && std::strlen(detail) <= 21u);
    TEST_ASSERT_NOT_NULL(std::strstr(title, "JAM"));

    // Option A guard: FORBIDDEN in armed Idle, WaitingSettle, or Fault with sensorBusIdle=false!
    bool flushed = false;
    TEST_ASSERT_EQUAL(DisplayError::Ok,
                      sup.syncFaultDisplayIfAllowed(display, SystemState::Idle, true, false, flushed));
    TEST_ASSERT_FALSE(flushed);
    TEST_ASSERT_EQUAL(DisplayError::Ok,
                      sup.syncFaultDisplayIfAllowed(display, SystemState::WaitingSettle, true, false, flushed));
    TEST_ASSERT_FALSE(flushed);
    TEST_ASSERT_EQUAL(DisplayError::Ok,
                      sup.syncFaultDisplayIfAllowed(display, SystemState::Fault, false, false, flushed));
    TEST_ASSERT_FALSE(flushed);

    // Allowed ONLY in quiescent Fault/Hold with sensorBusIdle=true!
    TEST_ASSERT_EQUAL(DisplayError::Ok,
                      sup.syncFaultDisplayIfAllowed(display, SystemState::Fault, true, false, flushed));
    TEST_ASSERT_TRUE(flushed);

    // Repeated call with no state/online change is skipped (no redundant 92 ms I2C flush!).
    flushed = true;
    TEST_ASSERT_EQUAL(DisplayError::Ok,
                      sup.syncFaultDisplayIfAllowed(display, SystemState::Fault, true, false, flushed));
    TEST_ASSERT_FALSE(flushed);

    // Online status flip in Fault triggers exactly one refresh.
    TEST_ASSERT_EQUAL(DisplayError::Ok,
                      sup.syncFaultDisplayIfAllowed(display, SystemState::Fault, true, true, flushed));
    TEST_ASSERT_TRUE(flushed);

    // M-01: Disarmed transition in Hold/Fault dirties OLED so DISARMED status flushes!
    auto req = makeValidRecoveryRequest(2000u);
    req.current.health.productionArmed = true;
    req.current.health.productionTimingGateClosed = true;
    TEST_ASSERT_TRUE(sup.attemptRecovery(req).allowed);
    TEST_ASSERT_FALSE(sup.isDisarmed());
    TEST_ASSERT_EQUAL(DisplayError::Ok,
                      sup.syncFaultDisplayIfAllowed(display, SystemState::Hold, true, true, flushed));
    TEST_ASSERT_TRUE(flushed);
    // Drop productionArmed -> disarmed transitions false -> true and MUST dirty OLED!
    auto disarmIn = makeHealthyInput(2100u, SystemState::Hold);
    disarmIn.health.productionArmed = false;
    sup.observeTick(disarmIn);
    TEST_ASSERT_TRUE(sup.isDisarmed());
    flushed = false;
    TEST_ASSERT_EQUAL(DisplayError::Ok,
                      sup.syncFaultDisplayIfAllowed(display, SystemState::Hold, true, true, flushed));
    TEST_ASSERT_TRUE(flushed);
}

inline void test_blynk_safety_gates_and_effective_sorter_permission() {
    VirtualClock clk;
    BlynkTransportPort tr{};
    tr.beginConnect = [](void*, const BlynkCredentials&, const BlynkServerConfig&, uint32_t) { return true; };
    tr.abortConnect = [](void*, uint32_t) {};
    tr.pollStatus = [](void*, uint32_t exp, uint32_t& out) {
        out = exp;
        return BlynkTransportStatus::Connected;
    };
    tr.writePin = [](void*, uint32_t, const BlynkPinWrite&, bool& conf) {
        conf = false;
        return true;
    };
    tr.pollCommand = [](void*, uint32_t, BlynkIncomingCommand&) { return false; };

    CloudClient cloud(clk.port(), tr);
    CloudClientConfig ccfg{};
    ccfg.credentials = {"TMPL_STAGE16_TEST", "Orange Sorter", "STAGE16_VALID_TEST_TOKEN"};
    TEST_ASSERT_EQUAL(CloudError::Ok, cloud.begin(ccfg));

    FaultSupervisor sup;
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin());

    // 1. Disarmed default: even if caller claims productionArmed=true + timingGateClosed=true
    //    before local recovery/authorization, buildLocalSafetyGates forces productionArmed=false!
    auto in = makeHealthyInput(1000u, SystemState::Idle);
    in.health.productionTimingGateClosed = true;
    in.health.productionArmed = true;
    auto perm = sup.computeEffectiveSorterPermission(cloud, in);
    TEST_ASSERT_FALSE(perm.enabled);
    TEST_ASSERT_FALSE(sup.buildLocalSafetyGates(in).productionArmed);

    // 2. Authorize local session -> now enabled=true when timing gate closed.
    auto req = makeValidRecoveryRequest(1100u);
    req.current.health.productionTimingGateClosed = true;
    req.current.health.productionArmed = true;
    TEST_ASSERT_TRUE(sup.attemptRecovery(req).allowed);
    perm = sup.computeEffectiveSorterPermission(cloud, in);
    TEST_ASSERT_TRUE(perm.enabled);
    TEST_ASSERT_FALSE(perm.stop);
    TEST_ASSERT_FALSE(perm.hardwareFault);

    // 3. Timing gate OPEN forces disarmed even after prior authorization!
    auto openGateIn = in;
    openGateIn.health.productionTimingGateClosed = false;
    TEST_ASSERT_FALSE(sup.buildLocalSafetyGates(openGateIn).productionArmed);
    TEST_ASSERT_FALSE(sup.computeEffectiveSorterPermission(cloud, openGateIn).enabled);

    // 4. Local stop during Measuring -> enabled=false, stop=true, hardwareFault=false
    //    (preserves Option A MeasurementHold::allowsWire() for clean color teardown!).
    auto stopIn = makeHealthyInput(1200u, SystemState::Measuring);
    stopIn.health.productionTimingGateClosed = true;
    stopIn.health.productionArmed = true;
    stopIn.health.localStopRequested = true;
    sup.observeTick(stopIn);
    perm = sup.computeEffectiveSorterPermission(cloud, stopIn);
    TEST_ASSERT_FALSE(perm.enabled);
    TEST_ASSERT_TRUE(perm.stop);
    TEST_ASSERT_FALSE(perm.hardwareFault);

    // 5. Sensor hardware fault during Measuring -> hardwareFault=true (forbids Wire cleanup!).
    auto hwIn = stopIn;
    hwIn.nowMs = 1250u;
    hwIn.health.localStopRequested = false;
    hwIn.health.lastColorError = ColorSensorError::ReadFailed;
    sup.observeTick(hwIn);
    perm = sup.computeEffectiveSorterPermission(cloud, hwIn);
    TEST_ASSERT_FALSE(perm.enabled);
    TEST_ASSERT_TRUE(perm.stop);
    TEST_ASSERT_TRUE(perm.hardwareFault);
    TEST_ASSERT_TRUE(sup.buildLocalSafetyGates(hwIn).hardwareFaultActive);
}

inline void test_fault_before_and_after_confirmed_exit_diagnostics() {
    FaultSupervisor sup;
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin());

    // Fault BEFORE confirmed exit -> faultAfterExit == false
    const auto preExit = makeEventRecord(1u, 1000u, CycleDisposition::Fault, CycleReason::Timeout,
                                         MaturityCategory::Matang, SizeCategory::Sedang, true, false);
    sup.observeOutcomeRecord(preExit);
    TEST_ASSERT_TRUE(sup.snapshot().hasObservedOutcome);
    TEST_ASSERT_EQUAL_UINT32(1u, sup.snapshot().lastObservedOutcomeCycleId);
    TEST_ASSERT_TRUE(sup.snapshot().lastOutcomeCommandedOpen);
    TEST_ASSERT_FALSE(sup.snapshot().lastOutcomeChamberExit);
    TEST_ASSERT_FALSE(sup.snapshot().lastOutcomeFaultAfterExit);
    TEST_ASSERT_EQUAL_UINT32(0u, sup.snapshot().faultAfterExitCount);
    TEST_ASSERT_FALSE(sup.snapshot().physicalBinArrivalConfirmed);

    // Fault AFTER confirmed exit -> faultAfterExit == true, chamberExit preserved, NEVER physical arrival!
    const auto postExit = makeEventRecord(2u, 2000u, CycleDisposition::Fault, CycleReason::Interlock,
                                          MaturityCategory::Mentah, SizeCategory::Besar, true, true);
    sup.observeOutcomeRecord(postExit);
    TEST_ASSERT_EQUAL_UINT32(2u, sup.snapshot().lastObservedOutcomeCycleId);
    TEST_ASSERT_TRUE(sup.snapshot().lastOutcomeCommandedOpen);
    TEST_ASSERT_TRUE(sup.snapshot().lastOutcomeChamberExit);
    TEST_ASSERT_TRUE(sup.snapshot().lastOutcomeFaultAfterExit);
    TEST_ASSERT_EQUAL_UINT32(1u, sup.snapshot().faultAfterExitCount);
    TEST_ASSERT_FALSE(sup.snapshot().physicalBinArrivalConfirmed);
}

inline void test_randomized_4000_step_safety_oracle_and_transition_pairs() {
    FaultSupervisor sup;
    FaultSupervisorConfig cfg{};
    cfg.jamPolicy.missingExitWindowMs = 600u;
    cfg.jamPolicy.persistentPresenceWindowMs = 1200u;
    cfg.jamPolicy.gateClosureObstructionWindowMs = 100u;
    cfg.jamPolicy.motionStagnationWindowMs = 500u;
    cfg.jamPolicy.clearanceObstructionWindowMs = 400u;
    cfg.jamPolicy.ambiguousEchoStreakLimit = 4u;
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin(cfg));

    const SystemState allStates[15] = {
        SystemState::Uninitialized, SystemState::Idle, SystemState::FruitDetected,
        SystemState::Measuring, SystemState::Classifying, SystemState::PositioningGuide,
        SystemState::ReleasingFruit, SystemState::WaitingSettle, SystemState::LoggingAndReset,
        SystemState::Fault, SystemState::GuideSettling, SystemState::ClosingGate,
        SystemState::WaitingClearance, SystemState::ReturningGuide, SystemState::Hold
    };

    uint32_t rng = 0xEC010016u;
    auto nextRng = [&]() -> uint32_t {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return rng;
    };

    uint32_t nowMs = 0xFFFFFC00u;  // Crosses uint32_t rollover inside random trace!
    uint32_t stateMask = 0u;
    uint32_t classMask = 0u;
    uint32_t jamMask = 0u;

    for (uint32_t step = 0u; step < 4'000u; ++step) {
        nowMs += 50u + (nextRng() % 250u);
        const uint32_t r = nextRng();
        const SystemState st = allStates[r % 15u];
        stateMask |= (1u << static_cast<uint8_t>(st));

        auto in = makeHealthyInput(nowMs, st);
        in.gateState = (st == SystemState::ReleasingFruit || st == SystemState::WaitingSettle)
            ? GateState::Open
            : (st == SystemState::ClosingGate ? GateState::Closing : GateState::Closed);
        in.gateMoving = (st == SystemState::ReleasingFruit || st == SystemState::ClosingGate);
        in.guideMoving = (st == SystemState::PositioningGuide || st == SystemState::ReturningGuide);

        const uint32_t faultRoll = (r >> 8) % 20u;
        if (faultRoll == 0u) in.health.lastColorError = ColorSensorError::ReadFailed;
        else if (faultRoll == 1u) in.health.sizeSensorReady = false;
        else if (faultRoll == 2u) { in.gateState = GateState::Fault; in.gateReady = false; }
        else if (faultRoll == 3u) in.health.hardwareFaultPinActive = true;
        else if (faultRoll == 4u) in.health.timingOverrunObserved = true;
        else if (faultRoll == 5u) in.health.calibrationReady = false;
        else if (faultRoll == 6u) in.health.modelReady = false;
        else if (faultRoll == 7u) in.health.gatePathClear = false;
        else if (faultRoll == 8u) in.health.downstreamClear = false;
        else if (faultRoll == 9u) in.health.localStopRequested = true;
        else if (faultRoll == 10u) in.remotePaused = true;
        else if (faultRoll == 11u) { in.health.wifiConnected = false; in.health.blynkConnected = false; }
        else if (faultRoll == 12u) in.health.offlineQueueOverflow = true;
        else if (faultRoll == 13u) in.health.serialBackpressureActive = true;
        else if (faultRoll == 14u) in.presence = {PresenceState::Occupied, 1u, PresenceEcho::FruitRange, true, false};
        else if (faultRoll == 15u) in.presence = {PresenceState::AwaitingExit, 1u, PresenceEcho::FruitRange, true, false};
        else if (faultRoll == 16u) {
            in.presence = {PresenceState::Unknown, 0u, PresenceEcho::Ambiguous, false, false};
            in.presenceSampleUpdated = true;
        }

        sup.observeTick(in);
        const auto snap = sup.snapshot();
        ReferenceSafetyOracle::assertBomAndSafetyInvariants(snap);
        classMask |= (1u << static_cast<uint8_t>(snap.activeClass));
        jamMask |= (1u << static_cast<uint8_t>(snap.activeJam));

        // Periodically attempt remote-only recovery (must fail if fault latched) and valid local recovery.
        if (step % 25u == 0u) {
            RecoveryRequestInput rem = makeValidRecoveryRequest(nowMs);
            rem.localOperatorRecoveryAck = false;
            rem.localRehomeAuthorized = false;
            rem.remoteAutoEnableRequested = true;
            const auto rep = sup.attemptRecovery(rem);
            TEST_ASSERT_FALSE(rep.allowed);
        } else if (step % 37u == 0u) {
            RecoveryRequestInput loc = makeValidRecoveryRequest(nowMs);
            const auto rep = sup.attemptRecovery(loc);
            TEST_ASSERT_TRUE(rep.allowed);
            TEST_ASSERT_FALSE(sup.hasLatchedFault());
            sup.notifyRehomeStarted();
        } else if (step % 500u == 0u) {
            sup.resetSession();
            TEST_ASSERT_TRUE(sup.isDisarmed());
        }
        ReferenceSafetyOracle::assertBomAndSafetyInvariants(sup.snapshot());
    }

    // Confirm all 15 states and multiple failure classes were exercised.
    TEST_ASSERT_EQUAL_UINT32(0x7FFFu, stateMask);
    TEST_ASSERT_TRUE((classMask & (1u << static_cast<uint8_t>(FailureClass::SafetyFault))) != 0u);
    TEST_ASSERT_TRUE((classMask & (1u << static_cast<uint8_t>(FailureClass::CommunicationFailure))) != 0u);
    TEST_ASSERT_TRUE(sup.snapshot().remoteRecoveryBypassBlockedCount > 0u);
    TEST_ASSERT_TRUE(sup.snapshot().recoverySuccessCount > 0u);
    (void)jamMask;
}

inline void test_remediation_c01_autonomous_sorter_fault_and_invalid_state_latch() {
    // C-01: Autonomous OrangeSorter entry to SystemState::Fault (e.g. rehome failure with cycleId=0
    // or Serial backpressure delaying CycleOutcome) MUST latch fault immediately in observeTick()!
    FaultSupervisor sup;
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin());

    auto in = makeHealthyInput(1000u, SystemState::Fault);
    const auto res = sup.observeTick(in);
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, res.error);
    TEST_ASSERT_TRUE(res.newlyLatchedFault);
    TEST_ASSERT_TRUE(sup.hasLatchedFault());
    TEST_ASSERT_TRUE(sup.snapshot().haltsLocalSorting);
    TEST_ASSERT_TRUE(sup.buildLocalSafetyGates(in).hardwareFaultActive);

    // Recovery in Fault succeeds and acknowledges the fault state so the next tick in Fault
    // (before sorter.begin() transitions to Uninitialized) does NOT spuriously re-latch!
    auto req = makeValidRecoveryRequest(1100u);
    TEST_ASSERT_TRUE(sup.attemptRecovery(req).allowed);
    TEST_ASSERT_FALSE(sup.hasLatchedFault());
    in.nowMs = 1104u;
    sup.observeTick(in);
    TEST_ASSERT_FALSE(sup.hasLatchedFault());

    // Invalid SystemState enum MUST ALWAYS latch hardware SafetyFault fail-closed!
    auto badEnum = makeHealthyInput(1200u, static_cast<SystemState>(99u));
    sup.observeTick(badEnum);
    TEST_ASSERT_TRUE(sup.hasLatchedFault());
    TEST_ASSERT_TRUE(sup.snapshot().hardwareFaultLatched);
}

inline void test_remediation_c02_bad_echo_counts_per_ping_not_per_4ms_tick() {
    // C-02: At 4 ms Option A cadence, 1 single transient bad echo persists across ~15 ticks
    // and MUST NOT latch AmbiguousPresence; only 5 distinct consecutive bad pings may latch!
    FaultSupervisor sup;
    FaultSupervisorConfig cfg{};
    cfg.jamPolicy.ambiguousEchoStreakLimit = 5u;
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin(cfg));

    auto in = makeHealthyInput(1000u, SystemState::Idle);
    in.presence = {PresenceState::Unknown, 0u, PresenceEcho::Ambiguous, false, false};
    in.presencePingId = 10u;

    // 15 ticks at 4 ms cadence all seeing the SAME pingId=10 -> streak MUST stay 1!
    for (int i = 0; i < 15; ++i) {
        in.nowMs += 4u;
        sup.observeTick(in);
        TEST_ASSERT_FALSE(sup.hasLatchedFault());
        TEST_ASSERT_EQUAL_UINT8(1u, sup.snapshot().consecutiveBadEchoCount);
    }

    // One good echo resets streak to 0 even before arrival/empty debounce sets liveEvidence=true!
    in.nowMs += 65u;
    in.presencePingId = 11u;
    in.presence = {PresenceState::Unknown, 0u, PresenceEcho::EmptyRange, false, false};
    sup.observeTick(in);
    TEST_ASSERT_EQUAL_UINT8(0u, sup.snapshot().consecutiveBadEchoCount);

    // 5 distinct consecutive bad pings latch AmbiguousPresence on ping #5!
    for (uint32_t k = 1u; k <= 5u; ++k) {
        in.nowMs += 65u;
        in.presencePingId = 11u + k;
        in.presence = {PresenceState::Unknown, 0u, PresenceEcho::Timeout, false, false};
        sup.observeTick(in);
        if (k < 5u) {
            TEST_ASSERT_FALSE(sup.hasLatchedFault());
        } else {
            TEST_ASSERT_TRUE(sup.hasLatchedFault());
            TEST_ASSERT_EQUAL(FailureCode::AmbiguousPresence, sup.snapshot().activeCode);
        }
    }
}

inline void test_remediation_c03_gate_held_closing_open_containment_and_i03_wire_guard() {
    // C-03: In Fault with GateState::Held (mid-travel after gate.holdCommand()), GateState::Closing,
    // or GateState::Open (even with commandedOpen=false), containment MUST NEVER recommend HoldClosedCommand!
    {
        const auto pHeld = evaluateStateContainment(
            SystemState::Fault, FailureClass::SuspectedObstruction, FailureCode::GateClosureObstructionJam,
            GateState::Held, true, true, true, true, false);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ActuatorContainmentAction::HoldCommand_AbortClose),
                                static_cast<uint8_t>(pHeld.gateS1Action));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ActuatorContainmentAction::HoldTarget_InterlockLocked),
                                static_cast<uint8_t>(pHeld.guideS2Action));
    }
    {
        const auto pClosing = evaluateStateContainment(
            SystemState::Fault, FailureClass::SafetyFault, FailureCode::InterlockViolation,
            GateState::Closing, true, true, false, false, false);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ActuatorContainmentAction::HoldCommand_AbortClose),
                                static_cast<uint8_t>(pClosing.gateS1Action));
    }
    {
        const auto pOpen = evaluateStateContainment(
            SystemState::Fault, FailureClass::SafetyFault, FailureCode::InterlockViolation,
            GateState::Open, true, true, false, false, false);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ActuatorContainmentAction::HoldOpen_DoNotAutoClose),
                                static_cast<uint8_t>(pOpen.gateS1Action));
    }
    {
        // Out-of-range GateState enum must fail closed to ReportRouteLost_ManualInspect!
        const auto pBad = evaluateStateContainment(
            SystemState::Idle, FailureClass::SafetyFault, FailureCode::ActuatorRouteLost,
            static_cast<GateState>(99u), true, true, false, false, true);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ActuatorContainmentAction::ReportRouteLost_ManualInspect),
                                static_cast<uint8_t>(pBad.gateS1Action));
        TEST_ASSERT_FALSE(pBad.allowWireCleanup);
    }

    // I-03: allowWireCleanup MUST be false for UltrasonicEchoFault, AmbiguousPresence,
    // InterlockViolation, and whenever gateState != GateState::Closed!
    TEST_ASSERT_FALSE(evaluateStateContainment(
        SystemState::Measuring, FailureClass::SafetyFault, FailureCode::UltrasonicEchoFault,
        GateState::Closed, true, true, false, false, true).allowWireCleanup);
    TEST_ASSERT_FALSE(evaluateStateContainment(
        SystemState::Measuring, FailureClass::SafetyFault, FailureCode::AmbiguousPresence,
        GateState::Closed, true, true, false, false, true).allowWireCleanup);
    TEST_ASSERT_FALSE(evaluateStateContainment(
        SystemState::Measuring, FailureClass::SafetyFault, FailureCode::InterlockViolation,
        GateState::Closed, true, true, false, false, true).allowWireCleanup);
    TEST_ASSERT_FALSE(evaluateStateContainment(
        SystemState::Fault, FailureClass::RecoverableOperational, FailureCode::LocalStopRequested,
        GateState::Held, true, true, false, false, true).allowWireCleanup);
}

inline void test_remediation_c04_outcome_dedup_stale_and_tampered_rejected_fail_closed() {
    FaultSupervisor sup;
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin());

    // Duplicate fault-after-exit outcome MUST NOT double-count faultAfterExitCount!
    const auto postExit = makeEventRecord(5u, 2000u, CycleDisposition::Fault, CycleReason::Interlock,
                                          MaturityCategory::Matang, SizeCategory::Sedang, true, true);
    sup.observeOutcomeRecord(postExit);
    sup.observeOutcomeRecord(postExit);  // Duplicate!
    TEST_ASSERT_EQUAL_UINT32(1u, sup.snapshot().faultAfterExitCount);

    // Stale older Success outcome MUST NOT rewind lastObservedOutcomeCycleId or alter state!
    const auto staleOk = makeEventRecord(4u, 1900u, CycleDisposition::Success, CycleReason::None);
    sup.observeOutcomeRecord(staleOk);
    TEST_ASSERT_EQUAL_UINT32(5u, sup.snapshot().lastObservedOutcomeCycleId);
    TEST_ASSERT_EQUAL(CycleDisposition::Fault, sup.snapshot().lastOutcomeDisposition);

    // Tampered Rejected record with openAccepted/commandedOpen/chamberExit MUST be rejected fail-closed!
    SortingEventRecord tampered = makeEventRecord(6u, 2100u, CycleDisposition::Fault, CycleReason::Interlock,
                                                  MaturityCategory::Matang, SizeCategory::Sedang, true, true);
    tampered.disposition = CycleDisposition::Rejected;
    sup.observeOutcomeRecord(tampered);
    TEST_ASSERT_EQUAL_UINT32(5u, sup.snapshot().lastObservedOutcomeCycleId);
    TEST_ASSERT_EQUAL_UINT32(0u, sup.snapshot().rejectionCount);
}

inline void test_remediation_c05_recovery_checks_guide_gate_moving_and_active_state() {
    FaultSupervisor sup;
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin());

    // Latch guide ActuatorRouteLost in PositioningGuide
    auto bad = makeHealthyInput(1000u, SystemState::PositioningGuide);
    bad.guideReady = false;
    sup.observeTick(bad);
    TEST_ASSERT_TRUE(sup.hasLatchedFault());

    // 1. Still guideReady == false -> MUST block recovery!
    auto r1 = makeValidRecoveryRequest(1100u);
    r1.current.guideReady = false;
    const auto rep1 = sup.evaluateRecovery(r1);
    TEST_ASSERT_FALSE(rep1.allowed);
    TEST_ASSERT_FALSE(rep1.actuatorsReady);
    TEST_ASSERT_TRUE((rep1.unmetMask & kRecoveryUnmetActuatorNotReady) != 0u);

    // 2. Attached gate with gateReady == false -> MUST block recovery!
    auto r2 = makeValidRecoveryRequest(1100u);
    r2.current.gateState = GateState::Open;
    r2.current.gateReady = false;
    TEST_ASSERT_FALSE(sup.evaluateRecovery(r2).allowed);
    TEST_ASSERT_FALSE(sup.evaluateRecovery(r2).actuatorsReady);

    // 3. Moving actuator -> MUST block recovery!
    auto r3 = makeValidRecoveryRequest(1100u);
    r3.current.gateMoving = true;
    TEST_ASSERT_FALSE(sup.evaluateRecovery(r3).allowed);
    TEST_ASSERT_FALSE(sup.evaluateRecovery(r3).actuatorsReady);

    // 4. Active running sorterState (e.g. ReleasingFruit) or invalid enum -> MUST block recovery!
    auto r4 = makeValidRecoveryRequest(1100u);
    r4.current.sorterState = SystemState::ReleasingFruit;
    TEST_ASSERT_FALSE(sup.evaluateRecovery(r4).allowed);
    r4.current.sorterState = static_cast<SystemState>(99u);
    TEST_ASSERT_FALSE(sup.evaluateRecovery(r4).allowed);

    // 5. guideFaultActive -> MUST block recovery!
    auto r5 = makeValidRecoveryRequest(1100u);
    r5.current.health.guideFaultActive = true;
    TEST_ASSERT_FALSE(sup.evaluateRecovery(r5).allowed);
}

inline void test_remediation_i01_i02_i04_i06_m01_m02_edge_cases() {
    // I-01: WaitingSettle exit observed at +300 ms, then non-live echo at +1,700 ms MUST NOT false-fire MissingConfirmedExitJam!
    {
        FaultSupervisor sup;
        FaultSupervisorConfig cfg{};
        cfg.jamPolicy.missingExitWindowMs = 1'600u;
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin(cfg));
        auto in = makeHealthyInput(1000u, SystemState::WaitingSettle);
        in.gateState = GateState::Open;
        in.presence = {PresenceState::AwaitingExit, 1u, PresenceEcho::FruitRange, true, false};
        sup.observeTick(in);
        // Fruit exits cleanly at +300 ms -> emptyLive!
        in.nowMs = 1300u;
        in.presence = {PresenceState::Empty, 0u, PresenceEcho::EmptyRange, true, false};
        sup.observeTick(in);
        // At +1,700 ms (past missingExitWindowMs while still finishing 2,000 ms holdMs), brief non-live echo:
        in.nowMs = 2700u;
        in.presence = {PresenceState::Empty, 0u, PresenceEcho::EmptyRange, false, false};
        sup.observeTick(in);
        TEST_ASSERT_FALSE(sup.hasLatchedFault());
        TEST_ASSERT_FALSE(sup.snapshot().inferredJam);
    }

    // I-02: Clock regression of 1 ms MUST NOT false-trigger any jam detector!
    {
        FaultSupervisor sup;
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin());
        auto in = makeHealthyInput(5000u, SystemState::WaitingSettle);
        in.gateState = GateState::Open;
        in.presence = {PresenceState::AwaitingExit, 1u, PresenceEcho::FruitRange, true, false};
        sup.observeTick(in);
        in.nowMs = 4999u;  // 1 ms regression!
        sup.observeTick(in);
        TEST_ASSERT_FALSE(sup.hasLatchedFault());
        TEST_ASSERT_EQUAL_UINT32(0u, sup.snapshot().currentStateDwellMs);
    }

    // I-04: AcquisitionError::InterlockLost, ColorSensorError::InvalidCalibration, and ModelNotReady in Classifying!
    {
        FaultSupervisor sup;
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin());
        auto in = makeHealthyInput(1000u, SystemState::Measuring);
        in.health.lastAcquisitionError = AcquisitionError::InterlockLost;
        sup.observeTick(in);
        TEST_ASSERT_TRUE(sup.hasLatchedFault());
        TEST_ASSERT_TRUE(sup.snapshot().hardwareFaultLatched);
        TEST_ASSERT_EQUAL(FailureCode::InterlockViolation, sup.snapshot().activeCode);
        TEST_ASSERT_FALSE(sup.snapshot().containment.allowWireCleanup);
    }
    {
        FaultSupervisor sup;
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin());
        auto in = makeHealthyInput(1000u, SystemState::Measuring);
        in.health.lastColorError = ColorSensorError::InvalidCalibration;
        sup.observeTick(in);
        TEST_ASSERT_TRUE(sup.hasLatchedFault());
        TEST_ASSERT_EQUAL(FailureCode::InvalidCalibration, sup.snapshot().activeCode);
        TEST_ASSERT_FALSE(sup.buildLocalSafetyGates(in).calibrationReady);
    }
    {
        FaultSupervisor sup;
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin());
        auto in = makeHealthyInput(1000u, SystemState::Classifying);
        in.health.lastClassifierError = classification::ClassifierError::ModelNotReady;
        sup.observeTick(in);
        TEST_ASSERT_FALSE(sup.buildLocalSafetyGates(in).modelReady);
    }

    // M-01 & M-02: disarmed transition dirties OLED; remoteBypassAttempted false when localOperatorAuthorized==true;
    // TimingOverrun on same tick as jam clears newlyInferredJam & does not increment inferredJamCount!
    {
        FaultSupervisor sup;
        FaultSupervisorConfig cfg{};
        cfg.jamPolicy.missingExitWindowMs = 500u;
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin(cfg));
        VirtualClock clk;
        clk.advanceOnUs = true;
        clk.tickCostUs = 500u;
        auto clkPort = clk.port();
        auto in = makeHealthyInput(1000u, SystemState::WaitingSettle);
        in.gateState = GateState::Open;
        in.presence = {PresenceState::AwaitingExit, 1u, PresenceEcho::FruitRange, true, false};
        sup.observeTick(in, &clkPort);

        clk.tickCostUs = 4500u;  // Overrun on exact jam tick!
        in.nowMs = 1500u;
        const auto res = sup.observeTick(in, &clkPort);
        TEST_ASSERT_TRUE(res.timingOverrun);
        TEST_ASSERT_FALSE(res.newlyInferredJam);
        TEST_ASSERT_EQUAL_UINT32(0u, sup.snapshot().inferredJamCount);

        auto req = makeValidRecoveryRequest(2000u);
        req.remoteAutoEnableRequested = true;  // Local operator ALSO authorized -> allowed, NOT bypass!
        const auto rep = sup.evaluateRecovery(req);
        TEST_ASSERT_TRUE(rep.allowed);
        TEST_ASSERT_FALSE(rep.remoteBypassAttempted);
    }
}

}  // namespace fault_test
