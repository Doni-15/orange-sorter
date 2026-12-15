#!/usr/bin/env python3
"""Isolated targeted mutation verification runner for Full Software Integration & STD-DIAG-01.

Tests 42 high-value non-equivalent mutations across Milestones A-E and Pass-1 Remediation:
- TimingHistogram & credential hygiene (Milestone A)
- SpscRingBuffer, NetworkWorkerBridge, & RetainedV4Tracker (Milestone B + C-04/I-03/I-04/M-05)
- Display (1 Wire tx/slot + RAII Wire timeout restore) & SortingOutcomePipeline (Milestone C + I-02/I-05)
- OrangeSorter(ProductionBindingTag), FaultSupervisor::disarm, & ProductionApplication (Milestone D + I-01/I-08)
- HardwareDiagnostics STD-DIAG-01 interlock, containment, PollingBlynk, & honesty (Milestone E + C-01/C-02/I-07/M-07)

Strictly non-destructive: compiles mutated copies inside an ephemeral TemporaryDirectory.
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
    "src/application/ProductionApplication.cpp",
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
    "src/cloud/NetworkWorkerBridge.cpp",
    "src/diagnostics/HardwareDiagnostics.cpp",
]

# Tuple: (id, test_main_rel, rel_file, old_snippet, new_snippet, description)
MUTATIONS: list[tuple[str, str, str, str, str, str]] = [
    # --- Milestone A: TimingHistogram & Credential Hygiene ---
    (
        "M01_hist_rollover_broken",
        "test/native/test_timing_histogram/test_main.cpp",
        "include/diagnostics/TimingHistogram.hpp",
        "return static_cast<uint32_t>(endUs - startUs);",
        "return endUs > startUs ? (endUs - startUs) : 0u;",
        "Break uint32_t rollover subtraction in elapsedMicros()",
    ),
    (
        "M02_hist_placeholder_disabled",
        "test/native/test_timing_histogram/test_main.cpp",
        "include/diagnostics/TimingHistogram.hpp",
        'return std::strstr(value, "REPLACE_ME") != nullptr ||\n           std::strstr(value, "REPLACE_WITH_") != nullptr;',
        "return false;",
        "Allow placeholder credentials through isPlaceholderCredential()",
    ),
    (
        "M03_hist_dropped_ignores_max",
        "test/native/test_timing_histogram/test_main.cpp",
        "include/diagnostics/TimingHistogram.hpp",
        "            if (sampleUs > maxUs_) {\n                maxUs_ = sampleUs;\n            }",
        "            if (storedCount_ < kTimingHistogramCapacity && sampleUs > maxUs_) {\n                maxUs_ = sampleUs;\n            }",
        "Ignore global maxUs update once histogram storage saturates",
    ),
    # --- Milestone B: SpscRingBuffer & NetworkWorkerBridge ---
    (
        "M04_spsc_capacity_off_by_one",
        "test/native/test_network_worker/test_main.cpp",
        "include/cloud/SpscRingBuffer.hpp",
        "if (static_cast<uint32_t>(tail - head) >= static_cast<uint32_t>(Capacity)) {",
        "if (static_cast<uint32_t>(tail - head) >= static_cast<uint32_t>(Capacity - 1u)) {",
        "Off-by-one capacity check in SpscRingBuffer::tryPush",
    ),
    (
        "M05_bridge_delivery_confirmed_lie",
        "test/native/test_network_worker/test_main.cpp",
        "src/cloud/NetworkWorkerBridge.cpp",
        "outDeliveryConfirmed = false;",
        "outDeliveryConfirmed = true;",
        "Falsely claim cloud delivery confirmation on Core-0 queue push",
    ),
    (
        "M06_bridge_stale_gen_write_accepted",
        "test/native/test_network_worker/test_main.cpp",
        "src/cloud/NetworkWorkerBridge.cpp",
        "        if (tel.generation != curGen || tel.generation != workerGeneration_ ||\n            (tel.blynkAttemptId != 0u && tel.blynkAttemptId != workerBlynkAttemptId_)) {",
        "        if (false && (tel.generation != curGen || tel.generation != workerGeneration_ ||\n            (tel.blynkAttemptId != 0u && tel.blynkAttemptId != workerBlynkAttemptId_))) {",
        "Allow stale generation/attempt writes to execute on backend",
    ),
    (
        "M07_bridge_stale_attempt_write_accepted",
        "test/native/test_network_worker/test_main.cpp",
        "src/cloud/NetworkWorkerBridge.cpp",
        "            (tel.blynkAttemptId != 0u && tel.blynkAttemptId != workerBlynkAttemptId_)) {",
        "            false) {",
        "Allow old reconnect-attempt writes onto new Blynk session",
    ),
    (
        "M08_bridge_stale_remote_cmd_accepted",
        "test/native/test_network_worker/test_main.cpp",
        "src/cloud/NetworkWorkerBridge.cpp",
        "        if (pkt.generation != curGen ||\n            (pkt.blynkAttemptId != 0u && pkt.blynkAttemptId != self.cachedStatus_.blynkAttemptId)) {",
        "        if (false && (pkt.generation != curGen ||\n            (pkt.blynkAttemptId != 0u && pkt.blynkAttemptId != self.cachedStatus_.blynkAttemptId))) {",
        "Accept stale remote V4 commands from old attempt/generation",
    ),
    (
        "M09_bridge_stall_detection_disabled",
        "test/native/test_network_worker/test_main.cpp",
        "src/cloud/NetworkWorkerBridge.cpp",
        "return static_cast<uint32_t>(core1NowMs - lastHeartbeatObservedMs_) >= stallTimeoutMs;",
        "return false;",
        "Disable Core-0 worker stall detection",
    ),
    (
        "M10_bridge_reset_does_not_bump_generation",
        "test/native/test_network_worker/test_main.cpp",
        "src/cloud/NetworkWorkerBridge.cpp",
        "uint32_t nextGen = generation_.load(std::memory_order_relaxed) + 1u;",
        "uint32_t nextGen = generation_.load(std::memory_order_relaxed);",
        "Fail to bump generation on requestWorkerReset()",
    ),
    # --- Milestone C: Incremental OLED Refresh (Alt-O1) ---
    (
        "M11_oled_preempt_guard_removed",
        "test/native/test_oled_incremental/test_main.cpp",
        "src/hardware/Display.cpp",
        "        if (!sensorBusIdle) {\n            // Strict STD-I2C-01 / Option A preemption: ZERO Wire traffic when sensor bus is not idle.",
        "        if (false && !sensorBusIdle) {\n            // Strict STD-I2C-01 / Option A preemption: ZERO Wire traffic when sensor bus is not idle.",
        "Allow OLED I2C chunk transactions while sensor bus is busy",
    ),
    (
        "M12_oled_dirty_mask_ignored_always_full",
        "test/native/test_oled_incremental/test_main.cpp",
        "src/hardware/Display.cpp",
        "            if (std::memcmp(buf + offset, lastSentBuffer_ + offset, kIncrementalChunkBytes) != 0) {",
        "            if (true || std::memcmp(buf + offset, lastSentBuffer_ + offset, kIncrementalChunkBytes) != 0) {",
        "Ignore dirty region tracking and flush all 64 chunks every time",
    ),
    (
        "M13_oled_nack_still_clears_dirty",
        "test/native/test_oled_incremental/test_main.cpp",
        "src/hardware/Display.cpp",
        "        addressWindowPrepared_ = false;\n        const uint32_t elapsedUs = static_cast<uint32_t>(readNowUs(optionalClock) - startedUs);\n        lastChunkDurationUs_ = elapsedUs;\n        if (elapsedUs > maxChunkDurationUs_) {\n            maxChunkDurationUs_ = elapsedUs;\n        }\n\n        if (!ok) {\n            // Preserve dirtyChunkMask_ & lastSentBuffer_ intact so failed chunk is never considered sent.\n            initialized_ = false;",
        "        addressWindowPrepared_ = false;\n        const uint32_t elapsedUs = static_cast<uint32_t>(readNowUs(optionalClock) - startedUs);\n        lastChunkDurationUs_ = elapsedUs;\n        if (elapsedUs > maxChunkDurationUs_) {\n            maxChunkDurationUs_ = elapsedUs;\n        }\n\n        if (!ok) {\n            dirtyChunkMask_ &= ~(uint64_t{1} << chunkIdx);\n            initialized_ = false;",
        "Clear dirty chunk bit even when I2C data NACK/timeout fails",
    ),
    (
        "M14_oled_nack_leaves_initialized",
        "test/native/test_oled_incremental/test_main.cpp",
        "src/hardware/Display.cpp",
        "        if (!ok) {\n            // Preserve dirtyChunkMask_ & lastSentBuffer_ intact so failed chunk is never considered sent.\n            initialized_ = false;\n            flushActive_ = false;\n            ++busErrorCount_;",
        "        if (!ok) {\n            // Preserve dirtyChunkMask_ & lastSentBuffer_ intact so failed chunk is never considered sent.\n            flushActive_ = false;\n            ++busErrorCount_;",
        "Leave Display initialized after incremental I2C failure",
    ),
    (
        "M15_pipeline_allows_incremental_during_measuring",
        "test/native/test_oled_incremental/test_main.cpp",
        "src/application/SortingOutcomePipeline.cpp",
        "           (state == SystemState::Idle || state == SystemState::Hold || state == SystemState::Fault);",
        "           (state == SystemState::Idle || state == SystemState::Hold || state == SystemState::Fault || state == SystemState::Measuring);",
        "Permit incremental OLED flush during active Measuring state",
    ),
    (
        "M16_pipeline_allows_full_flush_in_idle",
        "test/native/test_oled_incremental/test_main.cpp",
        "src/application/SortingOutcomePipeline.cpp",
        "    return sensorBusIdle && (state == SystemState::Hold || state == SystemState::Fault);",
        "    return sensorBusIdle && (state == SystemState::Idle || state == SystemState::Hold || state == SystemState::Fault);",
        "Permit blocking ~95ms full OLED flush during armed Idle",
    ),
    # --- Milestone D: Full Application Composition & Fail-Closed Production Gates ---
    (
        "M17_prod_sorter_allows_provisional_origin",
        "test/native/test_full_integration/test_main.cpp",
        "src/application/OrangeSorter.cpp",
        "        ? (profile.origin == models::CalibrationOrigin::Physical &&\n           productionTimingGateClosed_ && productionArmed_ && productionModelReady_)",
        "        ? (profile.origin != models::CalibrationOrigin::Unspecified)",
        "Bypass Physical calibration/timing/arm/model gates in ProductionSortingBinding",
    ),
    (
        "M18_prod_app_arm_bypasses_timing_gate",
        "test/native/test_full_integration/test_main.cpp",
        "src/application/ProductionApplication.cpp",
        "    if (!gates.productionTimingGateClosed ||\n        !gates.physicalCalibrationVerified ||",
        "    if (false ||\n        !gates.physicalCalibrationVerified ||",
        "Allow requestArm() while productionTimingGateClosed is OPEN",
    ),
    (
        "M19_prod_app_arm_bypasses_calibration",
        "test/native/test_full_integration/test_main.cpp",
        "src/application/ProductionApplication.cpp",
        "        !gates.physicalCalibrationVerified ||\n        !gates.actualModelReady ||",
        "        false ||\n        !gates.actualModelReady ||",
        "Allow requestArm() without verified physical calibration",
    ),
    (
        "M20_prod_app_arm_bypasses_model_ready",
        "test/native/test_full_integration/test_main.cpp",
        "src/application/ProductionApplication.cpp",
        "        !gates.actualModelReady ||\n        !gates.colorSensorReady ||",
        "        false ||\n        !gates.colorSensorReady ||",
        "Allow requestArm() when RF model is ModelNotReady",
    ),
    (
        "M21_prod_app_arm_bypasses_local_operator",
        "test/native/test_full_integration/test_main.cpp",
        "src/application/ProductionApplication.cpp",
        "    if (!initialized_ || !localOperatorConfirmed) {",
        "    if (!initialized_) {",
        "Allow requestArm() without explicit local operator confirmation",
    ),
    (
        "M22_prod_app_arm_bypasses_fault_latch",
        "test/native/test_full_integration/test_main.cpp",
        "src/application/ProductionApplication.cpp",
        "        deps_.faultSupervisor.hasLatchedFault()) {",
        "        false) {",
        "Allow requestArm() while FaultSupervisor fault is latched",
    ),
    (
        "M23_prod_app_allows_network_in_measuring",
        "test/native/test_full_integration/test_main.cpp",
        "src/application/ProductionApplication.cpp",
        "        case SystemState::Fault:\n            return true;\n        default:\n            return false;",
        "        case SystemState::Fault:\n        case SystemState::Measuring:\n            return true;\n        default:\n            return false;",
        "Permit network I/O during active Measuring state",
    ),
    # --- Milestone E: Interactive Hardware Diagnostics (STD-DIAG-01) ---
    (
        "M24_diag_s2_interlock_removed",
        "test/native/test_hardware_diagnostics/test_main.cpp",
        "src/diagnostics/HardwareDiagnostics.cpp",
        "    if (isS2 && !isS1SafeForS2(srv)) {",
        "    if (false && isS2 && !isS1SafeForS2(srv)) {",
        "Remove S1/S2 interlock guard before S2 diagnostic movement",
    ),
    (
        "M25_diag_servo_auto_pass_without_operator",
        "test/native/test_hardware_diagnostics/test_main.cpp",
        "src/diagnostics/HardwareDiagnostics.cpp",
        "        if (activeState_ == ActiveState::S2Moving && !srv.guideMoving) {\n            activeState_ = ActiveState::AwaitOperatorVerdict;\n            phaseStartedAtMs_ = nowMs;\n            io_.writeText(io_.context,\n                          \"[ACTUATOR] Commanded endpoint reached (NOT physical proof). Confirm physical motion? (Y/N/S):\\n\");",
        "        if (activeState_ == ActiveState::S2Moving && !srv.guideMoving) {\n            finishTest(activeSlot_, DiagnosticStatus::Pass, \"AUTO_PASS\", \"\", nowMs);\n            activeState_ = ActiveState::Idle;",
        "Fabricate physical PASS on commanded servo endpoint without operator Y/N/S",
    ),
    (
        "M26_diag_ai_12_fabricates_pass_without_model",
        "test/native/test_hardware_diagnostics/test_main.cpp",
        "src/diagnostics/HardwareDiagnostics.cpp",
        "    if (!rd.actualRfModelReady) {\n        finishTest(DiagnosticTestSlot::T12_AiActualModel, DiagnosticStatus::Blocked,",
        "    if (false && !rd.actualRfModelReady) {\n        finishTest(DiagnosticTestSlot::T12_AiActualModel, DiagnosticStatus::Blocked,",
        "Fabricate PASS on Menu 12 actual AI check when RF model is ModelNotReady",
    ),
    (
        "M27_diag_15_bypasses_readiness_gates",
        "test/native/test_hardware_diagnostics/test_main.cpp",
        "src/diagnostics/HardwareDiagnostics.cpp",
        "    if (!rd.productionTimingGateClosed || !rd.physicalCalibrationVerified ||\n        !rd.actualRfModelReady || !rd.sensorsReady || !rd.actuatorsReady) {",
        "    if (false && (!rd.productionTimingGateClosed || !rd.physicalCalibrationVerified ||\n        !rd.actualRfModelReady || !rd.sensorsReady || !rd.actuatorsReady)) {",
        "Allow Menu 15 integrated sorting cycle to bypass readiness gates",
    ),
    (
        "M28_diag_abort_skips_containment",
        "test/native/test_hardware_diagnostics/test_main.cpp",
        "src/diagnostics/HardwareDiagnostics.cpp",
        "    // Apply state-specific safe containment (NEVER unconditional detach or blind close!).\n    hw_.applyContainment(hw_.context, lastAbortContainment_);",
        "    // Apply state-specific safe containment (NEVER unconditional detach or blind close!).\n    // mutated: skipped applyContainment",
        "Skip state-specific containment on Menu 00 Abort",
    ),
    (
        "M29_diag_timeout_ignored",
        "test/native/test_hardware_diagnostics/test_main.cpp",
        "src/diagnostics/HardwareDiagnostics.cpp",
        "        if (elapsedReached(nowMs, phaseStartedAtMs_, config_.confirmationTimeoutMs)) {\n            handleAbort(nowMs, \"ConfirmationTimeout\");\n        }",
        "        if (false && elapsedReached(nowMs, phaseStartedAtMs_, config_.confirmationTimeoutMs)) {\n            handleAbort(nowMs, \"ConfirmationTimeout\");\n        }",
        "Disable operator confirmation timeout abort",
    ),
    (
        "M30_diag_oled_deferred_fabricates_pass",
        "test/native/test_hardware_diagnostics/test_main.cpp",
        "src/diagnostics/HardwareDiagnostics.cpp",
        "    if (o.displayError == DisplayError::DeviceNotFound) {\n        finishTest(DiagnosticTestSlot::T08_OledDisplay, DiagnosticStatus::Skipped,",
        "    if (o.displayError == DisplayError::DeviceNotFound) {\n        finishTest(DiagnosticTestSlot::T08_OledDisplay, DiagnosticStatus::Pass,",
        "Fabricate PASS on Menu 08 OLED when physical module is absent/deferred",
    ),
    # --- Pass-1 Remediation Targeted Mutations (C-01..C-04, I-01..I-08, M-05, M-07) ---
    (
        "M31_bridge_heartbeat_skips_when_ring_empty",
        "test/native/test_network_worker/test_main.cpp",
        "src/cloud/NetworkWorkerBridge.cpp",
        "    if (optionalCore1NowMs != nullptr && cachedStatus_.heartbeat != 0u) {",
        "    if (false && optionalCore1NowMs != nullptr && cachedStatus_.heartbeat != 0u) {",
        "Disable post-drain heartbeat refresh (reintroduces I-03 false stall)",
    ),
    (
        "M32_bridge_v4_stamps_core1_generation",
        "test/native/test_network_worker/test_main.cpp",
        "src/cloud/NetworkWorkerBridge.cpp",
        "    pkt.generation = workerGeneration_;",
        "    pkt.generation = generation_.load(std::memory_order_acquire);",
        "Stamp Core-1 generation on incoming V4 (reintroduces I-04 reset race)",
    ),
    (
        "M33_v4_tracker_connect_retained_disabled",
        "test/native/test_network_worker/test_main.cpp",
        "include/cloud/Esp32NetworkWorker.hpp",
        "        if (connecting || !hasConnectedStamp) {\n            cmd.retained = true;",
        "        if (false && (connecting || !hasConnectedStamp)) {\n            cmd.retained = true;",
        "Disable connecting-phase retained tagging (reintroduces C-04 retained V4 bypass)",
    ),
    (
        "M34_oled_timeout_guard_skips_restore",
        "test/native/test_oled_incremental/test_main.cpp",
        "src/hardware/Display.cpp",
        "            ~ScopedWireTimeout() {\n                Wire.setTimeOut(previousMs);\n            }",
        "            ~ScopedWireTimeout() {\n            }",
        "Skip Wire.setTimeOut restoration on exit (reintroduces I-02 timeout leak)",
    ),
    (
        "M35_oled_preempt_preserves_stale_addr_window",
        "test/native/test_oled_incremental/test_main.cpp",
        "src/hardware/Display.cpp",
        "            addressWindowPrepared_ = false;\n            if (!preempted_) {",
        "            if (!preempted_) {",
        "Skip invalidating prepared GDDRAM window on mid-pair preemption (I-02)",
    ),
    (
        "M36_pipeline_ignores_display_frame_sequence",
        "test/native/test_oled_incremental/test_main.cpp",
        "src/application/SortingOutcomePipeline.cpp",
        "    const bool needsStage = !hasStagedDisplayFrame_ ||\n                            (lastStagedDisplayFrameSeq_ != dispFrameSeq) ||",
        "    const bool needsStage = !hasStagedDisplayFrame_ ||\n                            false ||",
        "Ignore Display frameSequence change on syncDisplayIncremental (reintroduces I-05)",
    ),
    (
        "M37_prod_app_request_arm_skips_fault_recovery",
        "test/native/test_full_integration/test_main.cpp",
        "src/application/ProductionApplication.cpp",
        "    const auto rep = deps_.faultSupervisor.attemptRecovery(req);\n    if (!rep.allowed || deps_.faultSupervisor.isDisarmed()) {",
        "    (void)req;\n    if (false) {",
        "Bypass FaultSupervisor::attemptRecovery in requestArm (reintroduces I-01 split-brain)",
    ),
    (
        "M38_prod_app_disarm_skips_fault_supervisor_disarm",
        "test/native/test_full_integration/test_main.cpp",
        "src/application/ProductionApplication.cpp",
        "void ProductionApplication::disarm() {\n    disarmed_ = true;\n    deps_.faultSupervisor.disarm();",
        "void ProductionApplication::disarm() {\n    disarmed_ = true;",
        "Skip FaultSupervisor::disarm() in ProductionApplication::disarm() (I-01)",
    ),
    (
        "M39_prod_app_skips_post_tick_obs_refresh",
        "test/native/test_full_integration/test_main.cpp",
        "src/application/ProductionApplication.cpp",
        "    // observe any state transition produced by deps_.sorter.tick() in this exact iteration (I-08).\n    obs.sorterState = deps_.sorter.state();\n    obs.acquisitionActive = deps_.acquisition.active();",
        "    // observe any state transition produced by deps_.sorter.tick() in this exact iteration (I-08).\n    // mutated: skipped post-tick obs refresh\n    obs.acquisitionActive = deps_.acquisition.active();",
        "Keep stale pre-tick obs.sorterState for buildLiveStatus (reintroduces I-08)",
    ),
    (
        "M40_diag_abort_skips_gate_hold_command",
        "test/native/test_hardware_diagnostics/test_main.cpp",
        "src/diagnostics/HardwareDiagnostics.cpp",
        "    if (gate.isReady() && gate.isMoving()) {\n        gate.holdCommand();",
        "    if (false && gate.isReady() && gate.isMoving()) {\n        gate.holdCommand();",
        "Skip gate.holdCommand() in applyDiagnosticActuatorContainment (reintroduces C-01)",
    ),
    (
        "M41_diag_s2_allows_unconfirmed_s1",
        "test/native/test_hardware_diagnostics/test_main.cpp",
        "src/diagnostics/HardwareDiagnostics.cpp",
        "bool HardwareDiagnostics::isS1SafeForS2(const DiagServoSnapshot& srv) const {\n    return s1ClosedOperatorConfirmed_ &&",
        "bool HardwareDiagnostics::isS1SafeForS2(const DiagServoSnapshot& srv) const {\n    return true &&",
        "Allow S2 movement without operator-confirmed S1 closed (reintroduces I-07)",
    ),
    (
        "M42_diag_mid_motion_s1_fault_ignored",
        "test/native/test_hardware_diagnostics/test_main.cpp",
        "src/diagnostics/HardwareDiagnostics.cpp",
        "            if (!srv.gateReady || srv.gateState == GateState::Fault) {\n                s1ClosedOperatorConfirmed_ = false;",
        "            if (false && (!srv.gateReady || srv.gateState == GateState::Fault)) {\n                s1ClosedOperatorConfirmed_ = false;",
        "Ignore mid-motion S1 actuator fault during diagnostic ramp (reintroduces I-07)",
    ),
    (
        "M43_bridge_control_loop_skips_gen_sync",
        "test/native/test_network_worker/test_main.cpp",
        "src/cloud/NetworkWorkerBridge.cpp",
        "        // Sync generation immediately even if ResetSession was dropped under a full control ring (M2-02).\n        syncWorkerGeneration(curGen);",
        "        // mutated: skipped mid-loop syncWorkerGeneration (reintroduces M2-02)",
        "Skip mid-loop workerGeneration sync when ResetSession dropped (reintroduces M2-02)",
    ),
    (
        "M44_diag_15_timeout_skips_containment",
        "test/native/test_hardware_diagnostics/test_main.cpp",
        "src/diagnostics/HardwareDiagnostics.cpp",
        "            hw_.applyContainment(hw_.context, lastAbortContainment_);\n            finishTest(DiagnosticTestSlot::T15_IntegratedSortingCycle, DiagnosticStatus::Fail,",
        "            // mutated: skipped containment on Menu 15 timeout (reintroduces M2-03)\n            finishTest(DiagnosticTestSlot::T15_IntegratedSortingCycle, DiagnosticStatus::Fail,",
        "Skip actuator containment on Menu 15 integrated cycle timeout (reintroduces M2-03)",
    ),
    (
        "M45_prod_app_fault_oled_ignores_frame_seq",
        "test/native/test_full_integration/test_main.cpp",
        "src/application/ProductionApplication.cpp",
        "                lastStagedFaultOnline_ != isOnline || lastStagedFaultFrameSeq_ != dispFrameSeq) {",
        "                lastStagedFaultOnline_ != isOnline) {",
        "Ignore Display frameSequence change for fault banner re-staging (reintroduces M2-05)",
    ),
]


def find_unity_src() -> tuple[pathlib.Path, pathlib.Path]:
    candidates = sorted((CODE_HW / ".pio/libdeps/native").glob("Unity*/src"))
    if not candidates:
        raise RuntimeError("Unity library not found under code_hardware/.pio/libdeps/native")
    unity_dir = candidates[0]
    return unity_dir, unity_dir / "unity.c"


def build_and_run(
    work_dir: pathlib.Path,
    unity_dir: pathlib.Path,
    unity_obj: pathlib.Path,
    test_main_rel: str,
    bin_path: pathlib.Path,
) -> tuple[bool, str]:
    cmd = [
        "g++",
        "-std=c++17",
        "-O1",
        f"-I{work_dir / 'include'}",
        f"-I{work_dir / 'test/native/support'}",
        f"-I{unity_dir}",
        "-DORANGE_SORTER_NATIVE_CLASSIFICATION_TEST=1",
        "-DORANGE_SORTER_NATIVE_FSM_TEST=1",
        str(work_dir / test_main_rel),
        *[str(work_dir / s) for s in BASE_SOURCES],
        str(unity_obj),
        "-o",
        str(bin_path),
    ]
    comp = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
    if comp.returncode != 0:
        return False, f"COMPILE_ERROR:\n{comp.stderr}"
    run = subprocess.run([str(bin_path)], capture_output=True, text=True, timeout=30)
    return run.returncode == 0, run.stdout + run.stderr


def main() -> int:
    unity_dir, unity_c = find_unity_src()
    with tempfile.TemporaryDirectory(prefix="orange_sorter_mut18_") as td:
        td_path = pathlib.Path(td)
        work = td_path / "code_hardware"
        shutil.copytree(CODE_HW / "include", work / "include")
        shutil.copytree(CODE_HW / "src", work / "src")
        shutil.copytree(CODE_HW / "test/native", work / "test/native")

        unity_obj = td_path / "unity.o"
        subprocess.run(
            ["gcc", "-O1", f"-I{unity_dir}", "-c", str(unity_c), "-o", str(unity_obj)],
            check=True,
            timeout=30,
        )

        # Compile baseline object files once for blazing-fast per-mutation relink!
        obj_dir = td_path / "objs"
        obj_dir.mkdir()
        base_objs: dict[str, pathlib.Path] = {}
        common_flags = [
            "-std=c++17",
            "-O1",
            f"-I{work / 'include'}",
            f"-I{work / 'test/native/support'}",
            f"-I{unity_dir}",
            "-DORANGE_SORTER_NATIVE_CLASSIFICATION_TEST=1",
            "-DORANGE_SORTER_NATIVE_FSM_TEST=1",
        ]
        for s in BASE_SOURCES:
            obj = obj_dir / (s.replace("/", "_") + ".o")
            subprocess.run(["g++", *common_flags, "-c", str(work / s), "-o", str(obj)], check=True, timeout=60)
            base_objs[s] = obj

        # Baseline sanity across all 5 target suites
        suites = sorted({m[1] for m in MUTATIONS})
        suite_objs: dict[str, pathlib.Path] = {}
        for tm in suites:
            tobj = obj_dir / (tm.replace("/", "_") + ".o")
            subprocess.run(["g++", *common_flags, "-c", str(work / tm), "-o", str(tobj)], check=True, timeout=60)
            suite_objs[tm] = tobj
            b = td_path / ("base_" + tm.replace("/", "_"))
            subprocess.run(["g++", str(tobj), *[str(base_objs[s]) for s in BASE_SOURCES], str(unity_obj), "-o", str(b)],
                           check=True, timeout=60)
            r = subprocess.run([str(b)], capture_output=True, text=True, timeout=30)
            if r.returncode != 0:
                print(f"BASELINE_FAIL {tm}:\n{r.stdout}\n{r.stderr}", flush=True)
                return 1
        print(f"BASELINE_CLEAN ({len(suites)}/{len(suites)} suites PASS)", flush=True)

        detected = 0
        survivors: list[str] = []
        errors: list[str] = []

        for mid, tm, rel_file, old_s, new_s, desc in MUTATIONS:
            target = work / rel_file
            orig_text = target.read_text(encoding="utf-8")
            count = orig_text.count(old_s)
            if count != 1:
                errors.append(f"{mid}: snippet match count={count} in {rel_file}")
                print(f"ERROR    {mid}: snippet match count={count} in {rel_file}", flush=True)
                continue

            target.write_text(orig_text.replace(old_s, new_s, 1), encoding="utf-8")
            try:
                mut_bin = td_path / f"mut_{mid}"
                if rel_file.endswith(".cpp"):
                    mut_obj = td_path / f"mut_{mid}.o"
                    c = subprocess.run(["g++", *common_flags, "-c", str(target), "-o", str(mut_obj)],
                                       capture_output=True, text=True, timeout=60)
                    if c.returncode != 0:
                        errors.append(f"{mid}: compile error: {c.stderr}")
                        print(f"ERROR    {mid}: compile error", flush=True)
                        continue
                    link_objs = [str(suite_objs[tm])] + [
                        str(mut_obj if s == rel_file else base_objs[s]) for s in BASE_SOURCES
                    ] + [str(unity_obj)]
                    l = subprocess.run(["g++", *link_objs, "-o", str(mut_bin)],
                                       capture_output=True, text=True, timeout=60)
                    if l.returncode != 0:
                        errors.append(f"{mid}: link error: {l.stderr}")
                        print(f"ERROR    {mid}: link error", flush=True)
                        continue
                    run = subprocess.run([str(mut_bin)], capture_output=True, text=True, timeout=30)
                    passed = (run.returncode == 0)
                else:
                    # Header mutation: recompile owning test & any affected sources cleanly
                    ok, out_txt = build_and_run(work, unity_dir, unity_obj, tm, mut_bin)
                    if "COMPILE_ERROR" in out_txt:
                        errors.append(f"{mid}: {out_txt}")
                        print(f"ERROR    {mid}: header compile error", flush=True)
                        continue
                    passed = ok

                if not passed:
                    detected += 1
                    print(f"DETECTED {mid}: {desc}", flush=True)
                else:
                    survivors.append(f"{mid}: {desc}")
                    print(f"SURVIVED {mid}: {desc}", flush=True)
            finally:
                target.write_text(orig_text, encoding="utf-8")

        print(
            f"\nMUTATION_SUMMARY: detected={detected}/{len(MUTATIONS)} "
            f"survivors={len(survivors)} errors={len(errors)}",
            flush=True,
        )
        return 0 if (detected == len(MUTATIONS) and not survivors and not errors) else 1


if __name__ == "__main__":
    sys.exit(main())
