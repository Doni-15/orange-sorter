#!/usr/bin/env python3
"""Isolated Stage 16 targeted mutation verification runner (non-destructive).

Covers every mutation mandated by Stage 16 §11 across FaultSupervisor.cpp and
cross-boundary safety paths in OrangeSorter.cpp, SortingCounters.cpp, and CloudClient.cpp
using isolated temporary source copies (never modifies working tree files).
"""

from __future__ import annotations

import pathlib
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[3]
CODE_HW = ROOT / "code_hardware"

BASE_SOURCES = [
    "src/hardware/ColorSensor.cpp",
    "src/hardware/SizeSensor.cpp",
    "src/hardware/Display.cpp",
    "src/hardware/GateActuator.cpp",
    "src/hardware/SortingActuator.cpp",
    "src/calibration/ColorCalibration.cpp",
    "src/calibration/Ec01Diameter.cpp",
    "src/application/MeasurementAcquisition.cpp",
    "src/application/CooperativeAcquisition.cpp",
    "src/application/OrangeSorter.cpp",
    "src/application/SortingEventLogger.cpp",
    "src/application/SortingCounters.cpp",
    "src/application/SortingOutcomePipeline.cpp",
    "src/application/FaultSupervisor.cpp",
    "src/application/FruitPresenceTracker.cpp",
    "src/application/UltrasonicSampler.cpp",
    "src/application/ClassificationAdmission.cpp",
    "src/classification/MeasurementValidation.cpp",
    "src/classification/RuleBaselineClassifier.cpp",
    "src/classification/RandomForestClassifier.cpp",
    "src/classification/SortingDecision.cpp",
    "src/cloud/NetworkTimeService.cpp",
    "src/cloud/CloudClient.cpp",
    "src/cloud/OfflineRecordQueue.cpp",
]

# Each tuple: (id, rel_file, old_snippet, new_snippet, description)
MUTATIONS: list[tuple[str, str, str, str, str]] = [
    # --- A. Containment, Interlock & Wire Cleanup Safety ---
    (
        "M01_interlock_s2_locked_removed",
        "src/application/FaultSupervisor.cpp",
        "    } else if (gateNotConfirmedClosed) {\n        plan.guideS2Action = ActuatorContainmentAction::HoldTarget_InterlockLocked;",
        "    } else if (false && gateNotConfirmedClosed) {\n        plan.guideS2Action = ActuatorContainmentAction::HoldTarget_InterlockLocked;",
        "Remove S1/S2 interlock lock on S2 when gate is open/closing/route-lost",
    ),
    (
        "M02_unconditional_detach_allowed",
        "src/application/FaultSupervisor.cpp",
        "    plan.unconditionalDetachBothForbidden = true;",
        "    plan.unconditionalDetachBothForbidden = false;",
        "Permit unconditional detach of both servos as universal fault response",
    ),
    (
        "M03_auto_clear_cycling_enabled",
        "src/application/FaultSupervisor.cpp",
        "    plan.allowAutoClearCycling = false;",
        "    plan.allowAutoClearCycling = true;",
        "Allow automatic repeated servo cycling to clear suspected jam",
    ),
    (
        "M04_abort_close_in_closing_gate_removed",
        "src/application/FaultSupervisor.cpp",
        "    } else if (midCloseOrHeld) {\n        // Never command blind closure when gate is Closing or halted mid-travel (GateState::Held).\n        plan.gateS1Action = ActuatorContainmentAction::HoldCommand_AbortClose;",
        "    } else if (false && midCloseOrHeld) {\n        // Never command blind closure when gate is Closing or halted mid-travel (GateState::Held).\n        plan.gateS1Action = ActuatorContainmentAction::HoldCommand_AbortClose;",
        "Allow gate to keep closing or blindly close GateState::Held onto obstruction",
    ),
    (
        "M05_hold_open_during_release_removed",
        "src/application/FaultSupervisor.cpp",
        "    } else if (releaseOpenPhase) {\n        plan.gateS1Action = ActuatorContainmentAction::HoldOpen_DoNotAutoClose;",
        "    } else if (false && releaseOpenPhase) {\n        plan.gateS1Action = ActuatorContainmentAction::HoldOpen_DoNotAutoClose;",
        "Auto-close S1 blindly during ReleasingFruit/WaitingSettle jam",
    ),
    (
        "M06_wire_cleanup_without_hold_contract",
        "src/application/FaultSupervisor.cpp",
        "    plan.allowWireCleanup =\n        holdAllowsWire &&",
        "    plan.allowWireCleanup =\n        true &&",
        "Permit Wire cleanup even when MeasurementHold::allowsWire() is false",
    ),
    (
        "M07_wire_cleanup_allowed_on_hw_fault",
        "src/application/FaultSupervisor.cpp",
        "        !wireForbiddenCode &&\n        !gateRouteLost &&",
        "        true &&\n        !gateRouteLost &&",
        "Permit Wire cleanup during hardware/bus/sensor/actuator/interlock fault",
    ),
    (
        "M08_wire_cleanup_allowed_in_all_states",
        "src/application/FaultSupervisor.cpp",
        "        (plan.sourceState == SystemState::Measuring || plan.sourceState == SystemState::Fault) &&",
        "        true &&",
        "Permit Wire cleanup outside Measuring/Fault phases",
    ),
    # --- B. Jam Detection & Deadline Guards ---
    (
        "M09_missing_exit_jam_guard_removed",
        "src/application/FaultSupervisor.cpp",
        "    if (missingExitClockActive_ &&\n        elapsedReached(input.nowMs, missingExitSinceMs_, config_.jamPolicy.missingExitWindowMs)) {",
        "    if (false && missingExitClockActive_ &&\n        elapsedReached(input.nowMs, missingExitSinceMs_, config_.jamPolicy.missingExitWindowMs)) {",
        "Disable MissingConfirmedExitJam detection",
    ),
    (
        "M10_missing_exit_off_by_one",
        "src/application/FaultSupervisor.cpp",
        "    return d <= kHalfU32 && d >= windowMs;",
        "    return d <= kHalfU32 && d > windowMs;",
        "Off-by-one boundary on elapsedReached jam window guard",
    ),
    (
        "M11_gate_closure_obstruction_removed",
        "src/application/FaultSupervisor.cpp",
        "    if (gateClosureClockActive_ &&\n        elapsedReached(input.nowMs, gateClosureSinceMs_, config_.jamPolicy.gateClosureObstructionWindowMs)) {",
        "    if (false && gateClosureClockActive_ &&\n        elapsedReached(input.nowMs, gateClosureSinceMs_, config_.jamPolicy.gateClosureObstructionWindowMs)) {",
        "Disable GateClosureObstructionJam detection",
    ),
    (
        "M12_post_exit_clearance_jam_removed",
        "src/application/FaultSupervisor.cpp",
        "    if (clearanceClockActive_ &&\n        elapsedReached(input.nowMs, clearanceSinceMs_, config_.jamPolicy.clearanceObstructionWindowMs)) {",
        "    if (false && clearanceClockActive_ &&\n        elapsedReached(input.nowMs, clearanceSinceMs_, config_.jamPolicy.clearanceObstructionWindowMs)) {",
        "Disable PostExitClearanceObstructionJam detection",
    ),
    (
        "M13_motion_stagnation_jam_removed",
        "src/application/FaultSupervisor.cpp",
        "    if (motionClockActive_ &&\n        elapsedReached(input.nowMs, motionSinceMs_, config_.jamPolicy.motionStagnationWindowMs)) {",
        "    if (false && motionClockActive_ &&\n        elapsedReached(input.nowMs, motionSinceMs_, config_.jamPolicy.motionStagnationWindowMs)) {",
        "Disable MotionDeadlineStagnation jam detection",
    ),
    (
        "M14_persistent_occupancy_jam_removed",
        "src/application/FaultSupervisor.cpp",
        "    if (persistentPresenceClockActive_ &&\n        elapsedReached(input.nowMs, persistentPresenceSinceMs_, config_.jamPolicy.persistentPresenceWindowMs)) {",
        "    if (false && persistentPresenceClockActive_ &&\n        elapsedReached(input.nowMs, persistentPresenceSinceMs_, config_.jamPolicy.persistentPresenceWindowMs)) {",
        "Disable PersistentChamberOccupancyJam detection",
    ),
    (
        "M15_ambiguous_echo_streak_guard_removed",
        "src/application/FaultSupervisor.cpp",
        "    if (snapshot_.consecutiveBadEchoCount >= config_.jamPolicy.ambiguousEchoStreakLimit) {",
        "    if (false && snapshot_.consecutiveBadEchoCount >= config_.jamPolicy.ambiguousEchoStreakLimit) {",
        "Disable AmbiguousPresence consecutive bad echo safety fault",
    ),
    # --- C. Priority Ordering, Stop, Communication Isolation & Timing ---
    (
        "M16_fault_priority_inverted",
        "src/application/FaultSupervisor.cpp",
        "    if (static_cast<uint8_t>(cand.failureClass) > static_cast<uint8_t>(best.failureClass)) {",
        "    if (static_cast<uint8_t>(cand.failureClass) != 0u) {",
        "Corrupt failure priority so lower-severity stop/comm overwrites SafetyFault",
    ),
    (
        "M17_local_stop_ignored",
        "src/application/FaultSupervisor.cpp",
        "    if (input.health.localStopRequested) {\n        considerCandidate(best, {FailureClass::RecoverableOperational, FailureCode::LocalStopRequested,\n                                 JamInferenceKind::None, true, false, false, false});",
        "    if (false && input.health.localStopRequested) {\n        considerCandidate(best, {FailureClass::RecoverableOperational, FailureCode::LocalStopRequested,\n                                 JamInferenceKind::None, true, false, false, false});",
        "Ignore local stop request in failure classifier",
    ),
    (
        "M18_queue_overflow_halts_local_sorting",
        "src/application/FaultSupervisor.cpp",
        "    if (input.health.offlineQueueOverflow) {\n        considerCandidate(best, {FailureClass::CommunicationFailure, FailureCode::OfflineQueueOverflow,\n                                 JamInferenceKind::None, false, false, false, false});",
        "    if (input.health.offlineQueueOverflow) {\n        considerCandidate(best, {FailureClass::CommunicationFailure, FailureCode::OfflineQueueOverflow,\n                                 JamInferenceKind::None, true, true, false, false});",
        "Queue overflow erroneously halts local sorting and latches fault",
    ),
    (
        "M19_network_drop_halts_local_sorting",
        "src/application/FaultSupervisor.cpp",
        "    } else if (snapshot_.networkUnavailable) {\n        considerCandidate(best, {FailureClass::CommunicationFailure, FailureCode::NetworkUnavailable,\n                                 JamInferenceKind::None, false, false, false, false});",
        "    } else if (snapshot_.networkUnavailable) {\n        considerCandidate(best, {FailureClass::CommunicationFailure, FailureCode::NetworkUnavailable,\n                                 JamInferenceKind::None, true, false, false, false});",
        "Network unavailability erroneously halts local sorting",
    ),
    (
        "M20_option_a_budget_accepts_fault_allowance",
        "src/application/FaultSupervisor.cpp",
        "    if (config.maxTickDurationUs == 0u ||\n        config.maxTickDurationUs > config::SystemConfig::kHealthyTickUs) {",
        "    if (config.maxTickDurationUs == 0u ||\n        config.maxTickDurationUs > config::SystemConfig::kHeldColorFaultTickUs) {",
        "Allow supervisor to claim 8,000 us acquisition fault allowance instead of 4,000 us Option A",
    ),
    (
        "M21_timing_overrun_guard_removed",
        "src/application/FaultSupervisor.cpp",
        "        if (elapsedUs > config_.maxTickDurationUs) {",
        "        if (false && elapsedUs > config_.maxTickDurationUs) {",
        "Ignore supervisor Option A tick timing overrun",
    ),
    (
        "M22_reconnect_clears_latched_fault",
        "src/application/FaultSupervisor.cpp",
        "    } else {\n        // Fault remains latched even if transient input clears or WiFi/Blynk reconnects!",
        "    } else {\n        snapshot_.faultLatched = false; // Fault wrongly cleared on clear/reconnect!",
        "Allow transient clear or WiFi/Blynk reconnect to silently clear latched fault",
    ),
    # --- D. Recovery Authorization, Remote V4 Bypass & Reset Safety ---
    (
        "M23_unauthorized_recovery_without_local_auth",
        "src/application/FaultSupervisor.cpp",
        "    rep.localOperatorAuthorized =\n        request.localOperatorRecoveryAck &&\n        request.localRehomeAuthorized &&\n        !h.localStopRequested;",
        "    rep.localOperatorAuthorized =\n        request.localOperatorRecoveryAck || request.remoteAutoEnableRequested;",
        "Allow remote V4=1 to satisfy local operator recovery authorization",
    ),
    (
        "M24_recovery_ignores_model_not_ready",
        "src/application/FaultSupervisor.cpp",
        "    rep.modelReady = !hasModelNotReadyError(h);",
        "    rep.modelReady = true;",
        "Bypass ModelNotReady gate during recovery",
    ),
    (
        "M25_recovery_ignores_calibration_not_ready",
        "src/application/FaultSupervisor.cpp",
        "    rep.calibrationReady = !hasCalibrationError(h);",
        "    rep.calibrationReady = true;",
        "Bypass calibration readiness gate during recovery",
    ),
    (
        "M26_recovery_ignores_clearance",
        "src/application/FaultSupervisor.cpp",
        "    rep.clearanceConfirmed = h.gatePathClear && h.downstreamClear && chamberEmptyLive;",
        "    rep.clearanceConfirmed = true;",
        "Bypass gate/downstream/empty-chamber clearance during recovery",
    ),
    (
        "M27_recovery_ignores_pending_outcome",
        "src/application/FaultSupervisor.cpp",
        "    rep.noPendingOutcome = !c.hasPendingOutcome;",
        "    rep.noPendingOutcome = true;",
        "Bypass pending-outcome backpressure during recovery",
    ),
    (
        "M28_recovery_ignores_stale_cycle",
        "src/application/FaultSupervisor.cpp",
        "    rep.noStaleCycle = !c.staleCycleActive;",
        "    rep.noStaleCycle = true;",
        "Allow stale cycle/decision reuse during recovery",
    ),
    (
        "M29_recovery_ignores_timing_gate_when_armed",
        "src/application/FaultSupervisor.cpp",
        "    const bool timingGateMismatch = h.productionArmed && !h.productionTimingGateClosed;",
        "    const bool timingGateMismatch = false;",
        "Allow productionArmed recovery while production timing gate is OPEN",
    ),
    (
        "M30_rehome_auth_not_consumed",
        "src/application/FaultSupervisor.cpp",
        "    } else {\n        snapshot_.rehomeAuthorizedForNextBegin = false;\n        rehomeInProgress_ = false;\n    }",
        "    } else {\n        snapshot_.rehomeAuthorizedForNextBegin = true;\n        rehomeInProgress_ = false;\n    }",
        "Fail to revoke single-shot rehome authorization when disarmed/faulted",
    ),
    (
        "M31_reset_session_stays_armed",
        "src/application/FaultSupervisor.cpp",
        "        initialized_ = true;\n        snapshot_.initialized = true;\n        snapshot_.disarmed = true;",
        "        initialized_ = true;\n        snapshot_.initialized = true;\n        snapshot_.disarmed = false;",
        "resetSession() fails to return strictly DISARMED",
    ),
    (
        "M32_disarmed_bypass_in_safety_gates",
        "src/application/FaultSupervisor.cpp",
        "    gates.productionArmed =\n        input.health.productionArmed &&\n        gates.timingGateClosed &&\n        !snapshot_.disarmed;",
        "    gates.productionArmed = input.health.productionArmed;",
        "Bypass disarmed/timingGateClosed guard in buildLocalSafetyGates",
    ),
    (
        "M33_jam_omitted_from_blynk_fault_gate",
        "src/application/FaultSupervisor.cpp",
        "    gates.hardwareFaultActive =\n        snapshot_.faultLatched ||\n        input.health.hardwareFaultPinActive ||\n        input.health.guideFaultActive;",
        "    gates.hardwareFaultActive =\n        input.health.hardwareFaultPinActive ||\n        input.health.guideFaultActive;",
        "Allow remote V4=1 during latched jam by omitting faultLatched from hardwareFaultActive",
    ),
    (
        "M34_oled_option_a_guard_removed",
        "src/application/FaultSupervisor.cpp",
        "    if (!needsSync || !SortingOutcomePipeline::canFlushFullDisplay(sorterState, sensorBusIdle)) {",
        "    if (!needsSync) {",
        "Allow full ~92 ms OLED flush in armed Idle / active phases violating Option A",
    ),
    (
        "M35_missed_pipeline_snapshot_detector_removed",
        "src/application/FaultSupervisor.cpp",
        "    if (delta > 1u && delta <= kHalfU32) {\n        outMissedSnapshots = true;",
        "    if (false && delta > 1u && delta <= kHalfU32) {\n        outMissedSnapshots = true;",
        "Disable displayView() snapshot-overwrite ordering violation detector (§13)",
    ),
    (
        "M36_fault_after_exit_tracking_removed",
        "src/application/FaultSupervisor.cpp",
        "    snapshot_.lastOutcomeFaultAfterExit =\n        (event.disposition == CycleDisposition::Fault && event.chamberExit);",
        "    snapshot_.lastOutcomeFaultAfterExit = false;",
        "Fail to record fault-after-confirmed-exit diagnostic",
    ),
    (
        "M37_hold_rejection_clobbered_next_tick",
        "src/application/FaultSupervisor.cpp",
        "        const bool preserveHoldReason =\n            (state == SystemState::Hold) &&",
        "        const bool preserveHoldReason =\n            false && (state == SystemState::Hold) &&",
        "Clobber Hold rejection reason on next tick while still in Hold",
    ),
    # --- E. Cross-Boundary §11 Mutations (OrangeSorter, SortingCounters, CloudClient) ---
    (
        "M38_xboundary_fsm_invalid_decision_opens_gate",
        "src/application/OrangeSorter.cpp",
        "    if (status != classification::ClassifierError::Ok) {\n        finish(CycleDisposition::Rejected, CycleReason::Classification, millis());\n        return;\n    }",
        "    if (status != classification::ClassifierError::Ok) {\n        labels = {models::MaturityCategory::Matang, models::SizeCategory::Sedang, models::TargetBin::None, models::BusinessGrade::Unknown, true, io_->classifier.modelVersion()};\n    }",
        "Cross-boundary: invalid/Unknown classification coerced to Matang authorizing gate release",
    ),
    (
        "M39_xboundary_fsm_timeout_treated_as_exit",
        "src/application/OrangeSorter.cpp",
        "        case SystemState::WaitingSettle:\n            return reached(now, stateSinceMs_, io_->policy.releaseTimeoutMs);",
        "        case SystemState::WaitingSettle:\n            return false;",
        "Cross-boundary: disable entry releaseTimeoutMs + turn WaitingSettle timeout into confirmed exit",
    ),
    (
        "M40_xboundary_fsm_duplicate_outcome_allowed",
        "src/application/OrangeSorter.cpp",
        "    if (cycle_.cycleId && !outcome_) {",
        "    if (cycle_.cycleId || outcome_) {",
        "Cross-boundary: overwrite/emit duplicate CycleOutcome breaking backpressure",
    ),
    (
        "M41_xboundary_counters_fault_after_exit_lost",
        "src/application/SortingCounters.cpp",
        "    if ((event.disposition == CycleDisposition::Success || event.disposition == CycleDisposition::Fault) &&",
        "    if ((event.disposition == CycleDisposition::Success) &&",
        "Cross-boundary: fault after confirmed exit drops category count into invalid",
    ),
    (
        "M42_xboundary_cloud_remote_v4_bypasses_fault",
        "src/cloud/CloudClient.cpp",
        "    if (gates.hardwareFaultActive) {\n        reject(BlynkCommandRejectReason::HardwareFaultActive);\n        return;\n    }",
        "    if (false && gates.hardwareFaultActive) {\n        reject(BlynkCommandRejectReason::HardwareFaultActive);\n        return;\n    }",
        "Cross-boundary: remote V4=1 bypasses hardwareFaultActive in CloudClient",
    ),
    (
        "M43_xboundary_fsm_stop_request_ignored",
        "src/application/OrangeSorter.cpp",
        "    if (!permission.enabled || permission.stop) {\n        return CycleReason::Stop;\n    }",
        "    if (false && (!permission.enabled || permission.stop)) {\n        return CycleReason::Stop;\n    }",
        "Cross-boundary: stop request ignored by OrangeSorter fault classifier",
    ),
    (
        "M44_xboundary_fsm_release_deadline_removed",
        "src/application/OrangeSorter.cpp",
        "        case SystemState::WaitingSettle:\n            return reached(now, stateSinceMs_, io_->policy.releaseTimeoutMs);",
        "        case SystemState::WaitingSettle:\n            return false; // paired with line 647 removal below",
        "Cross-boundary: release deadline guard removed completely in WaitingSettle",
    ),
    # --- F. Pass-1 Review Remediation Mutations (C-01..C-05, I-01..I-06) ---
    (
        "M45_c01_autonomous_fault_state_not_latched",
        "src/application/FaultSupervisor.cpp",
        "    if (inputStateValid && state == SystemState::Fault && !faultStateAcknowledged_ &&\n        !snapshot_.faultLatched && !best.latchesFault) {",
        "    if (false && inputStateValid && state == SystemState::Fault && !faultStateAcknowledged_ &&\n        !snapshot_.faultLatched && !best.latchesFault) {",
        "C-01: Ignore autonomous OrangeSorter entry into SystemState::Fault",
    ),
    (
        "M46_c02_bad_echo_counts_every_tick",
        "src/application/FaultSupervisor.cpp",
        "    const bool newPresenceSample =\n        (input.presencePingId != 0u && input.presencePingId != lastPresencePingId_) ||\n        input.presenceSampleUpdated;",
        "    const bool newPresenceSample = true;",
        "C-02: Count persistent lastEcho on every 4 ms tick instead of per ping",
    ),
    (
        "M47_c03_gate_held_falls_through_to_closed",
        "src/application/FaultSupervisor.cpp",
        "    const bool midCloseOrHeld =\n        plan.sourceState == SystemState::ClosingGate ||\n        gateState == hardware::GateState::Closing ||\n        gateState == hardware::GateState::Held;",
        "    const bool midCloseOrHeld =\n        plan.sourceState == SystemState::ClosingGate;",
        "C-03: Fall through GateState::Held / Closing to HoldClosedCommand",
    ),
    (
        "M48_c04_duplicate_outcome_not_deduplicated",
        "src/application/FaultSupervisor.cpp",
        "        if (delta == 0u || delta > kHalfU32) {\n            return;\n        }",
        "        if (false && (delta == 0u || delta > kHalfU32)) {\n            return;\n        }",
        "C-04: Allow duplicate/stale CycleOutcome in observeOutcomeRecord",
    ),
    (
        "M49_c04_tampered_rejected_with_exit_accepted",
        "src/application/FaultSupervisor.cpp",
        "    if (event.disposition == CycleDisposition::Rejected &&\n        (event.openAccepted || event.commandedOpen || event.chamberExit)) {\n        return;\n    }",
        "    if (false && event.disposition == CycleDisposition::Rejected &&\n        (event.openAccepted || event.commandedOpen || event.chamberExit)) {\n        return;\n    }",
        "C-04: Accept tampered Rejected record carrying open/exit flags",
    ),
    (
        "M50_c05_recovery_ignores_guide_ready",
        "src/application/FaultSupervisor.cpp",
        "    const bool guideReadyOk = !h.guideFaultActive && (c.guideReady || coldBootGuideAllowed);",
        "    const bool guideReadyOk = true;",
        "C-05: Allow recovery while S2 guide is unready/faulted",
    ),
    (
        "M51_c05_recovery_allows_active_fsm_state",
        "src/application/FaultSupervisor.cpp",
        "    const bool stateEligible = isValidSystemState(c.sorterState) && isRecoveryEligibleState(c.sorterState);",
        "    const bool stateEligible = true;",
        "C-05: Allow recovery while OrangeSorter is in an active running state",
    ),
    (
        "M52_i01_waiting_settle_exit_observed_ignored",
        "src/application/FaultSupervisor.cpp",
        "        if (isEmptyLive(input.presence)) {\n            waitingSettleExitObserved_ = true;\n            missingExitClockActive_ = false;",
        "        if (false && isEmptyLive(input.presence)) {\n            waitingSettleExitObserved_ = true;\n            missingExitClockActive_ = false;",
        "I-01: False-fire MissingConfirmedExitJam after fruit already exited in WaitingSettle",
    ),
    (
        "M53_i02_clock_regression_triggers_jam",
        "src/application/FaultSupervisor.cpp",
        "    const uint32_t d = nowMs - sinceMs;\n    return d <= kHalfU32 && d >= windowMs;",
        "    const uint32_t d = nowMs - sinceMs;\n    return d >= windowMs;",
        "I-02: Allow backward clock regression to false-fire jam timers",
    ),
    (
        "M54_i05_single_shot_rehome_not_consumed_at_idle",
        "src/application/FaultSupervisor.cpp",
        "    if (rehomeInProgress_ && state != SystemState::Uninitialized) {\n        rehomeInProgress_ = false;\n    }",
        "    if (false && rehomeInProgress_ && state != SystemState::Uninitialized) {\n        rehomeInProgress_ = false;\n    }",
        "I-05: Leave rehomeInProgress_ armed forever after leaving Uninitialized",
    ),
]


def compile_and_run(build_dir: pathlib.Path, src_override: dict[str, pathlib.Path]) -> tuple[bool, str]:
    obj_dir = build_dir / "obj"
    obj_dir.mkdir(parents=True, exist_ok=True)
    exe = build_dir / "test_fault_handling"

    unity_src = CODE_HW / ".pio/libdeps/native/Unity/src/unity.c"
    unity_inc = CODE_HW / ".pio/libdeps/native/Unity/src"

    common_inc = [
        f"-I{CODE_HW / 'include'}",
        f"-I{CODE_HW / 'src/application'}",
        f"-I{CODE_HW / 'test/native/support'}",
        f"-I{CODE_HW / 'test/native/test_fault_handling'}",
        f"-I{unity_inc}",
        "-DORANGE_SORTER_NATIVE_CLASSIFICATION_TEST=1",
        "-DORANGE_SORTER_NATIVE_FSM_TEST=1",
    ]

    objs: list[pathlib.Path] = []
    unity_obj = obj_dir / "unity.o"
    if not unity_obj.exists():
        r = subprocess.run(
            ["gcc", "-O1", "-c", str(unity_src), f"-I{unity_inc}", "-o", str(unity_obj)],
            capture_output=True,
            text=True,
        )
        if r.returncode != 0:
            return False, f"UNITY_BUILD_ERR: {r.stderr}"
    objs.append(unity_obj)

    for rel in BASE_SOURCES:
        src_path = src_override.get(rel, CODE_HW / rel)
        key = rel.replace("/", "_") + (".mut" if rel in src_override else "")
        obj = obj_dir / (key + ".o")
        if rel in src_override or not obj.exists():
            r = subprocess.run(
                ["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", *common_inc, "-c", str(src_path), "-o", str(obj)],
                capture_output=True,
                text=True,
            )
            if r.returncode != 0:
                return False, f"COMPILE_ERR({rel}): {r.stderr.strip()[:300]}"
        objs.append(obj)

    main_obj = obj_dir / "test_main.o"
    if not main_obj.exists():
        r = subprocess.run(
            [
                "g++", "-std=c++17", "-O1", "-Wall", "-Wextra", *common_inc, "-c",
                str(CODE_HW / "test/native/test_fault_handling/test_main.cpp"), "-o", str(main_obj),
            ],
            capture_output=True,
            text=True,
        )
        if r.returncode != 0:
            return False, f"TEST_COMPILE_ERR: {r.stderr.strip()[:300]}"
    objs.append(main_obj)

    r = subprocess.run(["g++", "-O1", *[str(o) for o in objs], "-o", str(exe)], capture_output=True, text=True)
    if r.returncode != 0:
        return False, f"LINK_ERR: {r.stderr.strip()[:300]}"

    run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=30)
    if run.returncode == 0:
        return True, "PASSED"
    fail_lines = [ln for ln in (run.stdout + "\n" + run.stderr).splitlines() if ":FAIL:" in ln]
    detail = fail_lines[0] if fail_lines else f"EXIT={run.returncode}"
    return False, detail


def main() -> int:
    with tempfile.TemporaryDirectory(prefix="stage16_mut_") as tmp:
        tmp_dir = pathlib.Path(tmp)
        ok, detail = compile_and_run(tmp_dir, {})
        if not ok:
            print(f"BASELINE FAILED: {detail}")
            return 2
        print("BASELINE: PASS (Stage 16 suite clean)")

        detected = 0
        survivors: list[str] = []
        apply_errors: list[str] = []

        for mid, rel, old, new, desc in MUTATIONS:
            orig_path = CODE_HW / rel
            orig_text = orig_path.read_text(encoding="utf-8")
            count = orig_text.count(old)
            if count != 1:
                print(f"[APPLY_ERROR] {mid}: expected 1 match in {rel}, got {count}")
                apply_errors.append(mid)
                continue
            mutated = orig_text.replace(old, new, 1)
            # Paired defense-in-depth edits for OrangeSorter WaitingSettle dual releaseTimeoutMs checks:
            if mid == "M39_xboundary_fsm_timeout_treated_as_exit":
                s2 = "            } else if (reached(now, stateSinceMs_, policy.releaseTimeoutMs)) {\n                finish(CycleDisposition::Fault, CycleReason::Timeout, now);"
                r2 = "            } else if (reached(now, stateSinceMs_, policy.releaseTimeoutMs)) {\n                cycle_.chamberExit = true;\n                finish(CycleDisposition::Success, CycleReason::None, now);"
                assert mutated.count(s2) == 1
                mutated = mutated.replace(s2, r2, 1)
            elif mid == "M44_xboundary_fsm_release_deadline_removed":
                s2 = "            } else if (reached(now, stateSinceMs_, policy.releaseTimeoutMs)) {\n                finish(CycleDisposition::Fault, CycleReason::Timeout, now);"
                r2 = "            } else if (false) {\n                finish(CycleDisposition::Fault, CycleReason::Timeout, now);"
                assert mutated.count(s2) == 1
                mutated = mutated.replace(s2, r2, 1)
            mut_file = tmp_dir / f"{mid}_{orig_path.name}"
            mut_file.write_text(mutated, encoding="utf-8")
            passed, run_detail = compile_and_run(tmp_dir, {rel: mut_file})
            if not passed and not run_detail.startswith(("COMPILE_ERR", "LINK_ERR")):
                detected += 1
                print(f"[DETECTED] {mid}: {desc} -> {run_detail}")
            elif run_detail.startswith(("COMPILE_ERR", "LINK_ERR")):
                print(f"[BUILD_ERROR] {mid}: {run_detail}")
                apply_errors.append(mid)
            else:
                print(f"[SURVIVED] {mid}: {desc}")
                survivors.append(mid)

        print(f"\nSUMMARY: DETECTED={detected}/{len(MUTATIONS)} SURVIVORS={len(survivors)} ERRORS={len(apply_errors)}")
        if survivors or apply_errors:
            return 1
        return 0


if __name__ == "__main__":
    sys.exit(main())
