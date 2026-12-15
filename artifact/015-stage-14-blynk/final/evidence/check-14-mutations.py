#!/usr/bin/env python3
"""Use installed Unity and isolated C++ copies for Stage 14 Blynk Cloud fault mutations."""

from pathlib import Path
import os
import re
import shutil
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[3] / "code_hardware"
UNITY = ROOT / ".pio/libdeps/native/Unity/src"
CORE = Path("src/cloud/CloudClient.cpp")
SHARED_SOURCES = (
    "src/application/ClassificationAdmission.cpp",
    "src/application/CooperativeAcquisition.cpp",
    "src/application/FruitPresenceTracker.cpp",
    "src/application/OrangeSorter.cpp",
    "src/application/SortingCounters.cpp",
    "src/application/SortingEventLogger.cpp",
    "src/application/SortingOutcomePipeline.cpp",
    "src/application/UltrasonicSampler.cpp",
    "src/calibration/ColorCalibration.cpp",
    "src/calibration/Ec01Diameter.cpp",
    "src/classification/MeasurementValidation.cpp",
    "src/classification/RuleBaselineClassifier.cpp",
    "src/classification/SortingDecision.cpp",
    "src/cloud/NetworkTimeService.cpp",
    "src/hardware/ColorSensor.cpp",
    "src/hardware/Display.cpp",
    "src/hardware/GateActuator.cpp",
    "src/hardware/SizeSensor.cpp",
    "src/hardware/SortingActuator.cpp",
    "test/native/test_cloud_client/test_main.cpp",
)

MUTATIONS = (
    (
        "1. accept placeholder BLYNK_AUTH_TOKEN",
        "std::strcmp(config.credentials.authToken, \"REPLACE_WITH_BLYNK_AUTH_TOKEN\") == 0)",
        "false)",
    ),
    (
        "2. allow cloud maxTickDurationUs > 4000 us (Option A violation)",
        "p.maxTickDurationUs == 0u || p.maxTickDurationUs > config::SystemConfig::kHealthyTickUs)",
        "p.maxTickDurationUs == 0u)",
    ),
    (
        "3. allow flood-unsafe minWriteIntervalMs < 100 ms",
        "p.minWriteIntervalMs < kMinBlynkWriteIntervalMs || p.minWriteIntervalMs > kHalfU32 ||",
        "p.minWriteIntervalMs == 0u || p.minWriteIntervalMs > kHalfU32 ||",
    ),
    (
        "4. keep shallow raw authToken pointer instead of owned authTokenBuf_",
        "config_.credentials.authToken = authTokenBuf_;",
        "",
    ),
    (
        "5. wrong Virtual Pin: swap V8 Mentah and V3 Matang counters in event batch",
        "!appendIntWrite(outBatch, config::BlynkPins::kMentahCounter, static_cast<int32_t>(counters.mentahCount)) || !appendIntWrite(outBatch, config::BlynkPins::kSetengahMatangCounter, static_cast<int32_t>(counters.setengahMatangCount)) || !appendIntWrite(outBatch, config::BlynkPins::kMatangCounter, static_cast<int32_t>(counters.matangCount)) ||",
        "!appendIntWrite(outBatch, config::BlynkPins::kMatangCounter, static_cast<int32_t>(counters.mentahCount)) || !appendIntWrite(outBatch, config::BlynkPins::kSetengahMatangCounter, static_cast<int32_t>(counters.setengahMatangCount)) || !appendIntWrite(outBatch, config::BlynkPins::kMentahCounter, static_cast<int32_t>(counters.matangCount)) ||",
    ),
    (
        "6. wrong Virtual Pin: swap V5 Green and V6 Blue",
        "!appendIntWrite(outBatch, config::BlynkPins::kGreen, static_cast<int32_t>(ev.record.measurement.color.green)) || !appendIntWrite(outBatch, config::BlynkPins::kBlue, static_cast<int32_t>(ev.record.measurement.color.blue)))",
        "!appendIntWrite(outBatch, config::BlynkPins::kBlue, static_cast<int32_t>(ev.record.measurement.color.green)) || !appendIntWrite(outBatch, config::BlynkPins::kGreen, static_cast<int32_t>(ev.record.measurement.color.blue)))",
    ),
    (
        "7. wrong unit: omit mm-to-cm conversion on V1 Diameter",
        "const double diameterCm = static_cast<double>(mm) / 10.0;",
        "const double diameterCm = static_cast<double>(mm);",
    ),
    (
        "8. wrong size category label: Kecil -> Sedang",
        "case models::SizeCategory::Kecil: return \"Kecil\";",
        "case models::SizeCategory::Kecil: return \"Sedang\";",
    ),
    (
        "9. wrong business grade label: Ekonomis -> Standar",
        "case models::BusinessGrade::Ekonomis: return \"Ekonomis\";",
        "case models::BusinessGrade::Ekonomis: return \"Standar\";",
    ),
    (
        "10. wrong counter source: send invalidCount as Matang counter on status sync",
        "case 4u: initPinWriteInt(outPin, config::BlynkPins::kMatangCounter, static_cast<int32_t>(counters.matangCount));",
        "case 4u: initPinWriteInt(outPin, config::BlynkPins::kMatangCounter, static_cast<int32_t>(counters.invalidCount));",
    ),
    (
        "11. fabricate 0 RGB when color measurement is absent",
        "if (ev.hasColor) { if (!ev.record.measurement.color.valid) { return CloudError::InvalidPayload; }",
        "if (true) { if (false) { return CloudError::InvalidPayload; }",
    ),
    (
        "12. accept out-of-range diameter (> 150 mm) as valid",
        "return std::isfinite(mm) && mm > 0.0f && mm <= kMaxBlynkDiameterMm;",
        "return std::isfinite(mm) && mm > 0.0f;",
    ),
    (
        "13. remove telemetry rate-limit guard (minWriteIntervalMs)",
        "if (hasWrittenYet_ && (monotonicAccumMs_ - lastWriteAccumMs_) < static_cast<uint64_t>(config_.policy.minWriteIntervalMs)) { return; }",
        "if (false) { return; }",
    ),
    (
        "14. falsely treat wifiConnected as blynkConnected",
        "status_.wifiConnected = network.wifiConnected;",
        "status_.wifiConnected = network.wifiConnected; status_.blynkConnected = network.wifiConnected;",
    ),
    (
        "15. falsely equate local writePin submission with confirmed cloud delivery",
        "void CloudClient::recordSubmittedWrite(bool confirmed) { ++status_.submittedWriteCount; if (confirmed) {",
        "void CloudClient::recordSubmittedWrite(bool confirmed) { (void)confirmed; ++status_.submittedWriteCount; if (true) {",
    ),
    (
        "16. accept duplicate cycleId event publication",
        "const bool isDupOrOld = (cid == status_.lastAcceptedCycleId) || ((cid - status_.lastAcceptedCycleId) > kHalfU32);",
        "const bool isDupOrOld = false;",
    ),
    (
        "17. silently overwrite pending per-fruit event in submitCycleEvent",
        "if (pendingEvent_.has_value()) { ++status_.pendingBusyRejectCount; return CloudError::PendingEventBusy; } const uint32_t cid = stamped.stage11Event.record.sequenceId;",
        "if (false) { ++status_.pendingBusyRejectCount; return CloudError::PendingEventBusy; } const uint32_t cid = stamped.stage11Event.record.sequenceId;",
    ),
    (
        "17b. silently overwrite pending per-fruit event in submitHandoverReplayEvent",
        "if (pendingEvent_.has_value()) { ++status_.pendingBusyRejectCount; return CloudError::PendingEventBusy; } const uint32_t cid = handedEvent.stamped.stage11Event.record.sequenceId;",
        "if (false) { ++status_.pendingBusyRejectCount; return CloudError::PendingEventBusy; } const uint32_t cid = handedEvent.stamped.stage11Event.record.sequenceId;",
    ),
    (
        "18. drop pendingEvent_ on mid-batch write failure",
        "++status_.partialBatchFailureCount; ++status_.disconnectCount; transport_.abortConnect(transport_.context, status_.currentAttemptId); enterBackoff(BlynkFailureReason::TransportWriteFailed); } } }",
        "++status_.partialBatchFailureCount; ++status_.disconnectCount; pendingEvent_.reset(); transport_.abortConnect(transport_.context, status_.currentAttemptId); enterBackoff(BlynkFailureReason::TransportWriteFailed); } } }",
    ),
    (
        "19. skip abortConnect on connect timeout",
        "if ((monotonicAccumMs_ - attemptStartedAccumMs_) >= static_cast<uint64_t>(config_.policy.connectTimeoutMs)) { transport_.abortConnect(transport_.context, status_.currentAttemptId);",
        "if ((monotonicAccumMs_ - attemptStartedAccumMs_) >= static_cast<uint64_t>(config_.policy.connectTimeoutMs)) {",
    ),
    (
        "20. skip active transport teardown in reset()",
        "void CloudClient::reset() { if (initialized_ && transport_.bound()) {",
        "void CloudClient::reset() { if (false) {",
    ),
    (
        "21. ignore autoConnectEnabled_ hold after requestDisconnect()",
        "case BlynkConnectionState::WaitingForWifi: case BlynkConnectionState::Disconnected: { if (autoConnectEnabled_) {",
        "case BlynkConnectionState::WaitingForWifi: case BlynkConnectionState::Disconnected: { if (true) {",
    ),
    (
        "22. ignore InvalidToken AuthFailed halt (retry storm instead)",
        "} else if (trSt == BlynkTransportStatus::InvalidToken) { transport_.abortConnect(transport_.context, status_.currentAttemptId); status_.blynkState = BlynkConnectionState::AuthFailed;",
        "} else if (false) { transport_.abortConnect(transport_.context, status_.currentAttemptId); status_.blynkState = BlynkConnectionState::AuthFailed;",
    ),
    (
        "23. accept stale retained V4 = 1 auto-enable command",
        "if (cmd.retained) { reject(BlynkCommandRejectReason::StaleCommand); return; }",
        "if (false) { reject(BlynkCommandRejectReason::StaleCommand); return; }",
    ),
    (
        "24. ignore stale sessionId or replayed commandSeq on V4",
        "if (staleSession || staleSeq) { reject(BlynkCommandRejectReason::StaleCommand); return; }",
        "if (false) { reject(BlynkCommandRejectReason::StaleCommand); return; }",
    ),
    (
        "25. accept non-V4 incoming virtual pin",
        "if (cmd.vpin != config::BlynkPins::kAutoMode) { reject(BlynkCommandRejectReason::InvalidPin); return; }",
        "if (false) { reject(BlynkCommandRejectReason::InvalidPin); return; }",
    ),
    (
        "26. remote V4 = 1 bypasses productionArmed (DisarmedProduction)",
        "if (!gates.productionArmed) { reject(BlynkCommandRejectReason::DisarmedProduction); return; }",
        "if (false) { reject(BlynkCommandRejectReason::DisarmedProduction); return; }",
    ),
    (
        "27. remote V4 = 1 bypasses calibrationReady",
        "if (!gates.calibrationReady) { reject(BlynkCommandRejectReason::CalibrationNotReady); return; }",
        "if (false) { reject(BlynkCommandRejectReason::CalibrationNotReady); return; }",
    ),
    (
        "28. remote V4 = 1 bypasses hardwareFaultActive",
        "if (gates.hardwareFaultActive) { reject(BlynkCommandRejectReason::HardwareFaultActive); return; }",
        "if (false) { reject(BlynkCommandRejectReason::HardwareFaultActive); return; }",
    ),
    (
        "29. remote V4 = 1 bypasses gate/downstream clearance",
        "if (!gates.gatePathClear || !gates.downstreamClear) { reject(BlynkCommandRejectReason::ClearanceNotConfirmed); return; }",
        "if (false) { reject(BlynkCommandRejectReason::ClearanceNotConfirmed); return; }",
    ),
    (
        "30. ignore transport timing overrun (> maxTickDurationUs)",
        "status_.lastTickOverrun = (elapsedUs > config_.policy.maxTickDurationUs);",
        "status_.lastTickOverrun = false;",
    ),
    (
        "31. omit midElapsedUs <= maxTickDurationUs guard before command poll & writes",
        "const uint32_t midElapsedUs = clock_.nowUs(clock_.context) - startedUs; if (midElapsedUs <= config_.policy.maxTickDurationUs) { BlynkIncomingCommand cmd{};",
        "const uint32_t midElapsedUs = clock_.nowUs(clock_.context) - startedUs; (void)midElapsedUs; if (true) { BlynkIncomingCommand cmd{};",
    ),
    (
        "32. stale Connected poll falls through to pollCommand and writes",
        "if (reportedAttempt != status_.currentAttemptId) { ++status_.staleCallbackCount; break; }",
        "if (reportedAttempt != status_.currentAttemptId) { ++status_.staleCallbackCount; }",
    ),
    (
        "33. computeSorterPermission ignores remotePaused_ (V4=0 fails to stop sorter)",
        "perm.enabled = gates.allowsAutoSorting() && !remotePaused_;",
        "perm.enabled = gates.allowsAutoSorting();",
    ),
    (
        "34. C-01a: omit refreshLivePinIfNeeded before event writePin (stale V7/V14/V8 clobber)",
        "refreshLivePinIfNeeded(pin, liveStatus, remotePaused_, hasLatestStatus_, latestCounters_);",
        "",
    ),
    (
        "35. C-01b: omit scheduling statusSyncPending on remotePaused_ V4=0 change",
        "if (!remotePaused_) { statusSyncPending_ = true; statusSyncCursor_ = 0u; status_.statusSyncPending = true; }",
        "if (!remotePaused_) { }",
    ),
    (
        "36. C-02: omit resetting hasAcceptedCommandSeq_ on new Blynk session",
        "status_.activeSessionId = nextNonZeroId(nextSessionId_); hasAcceptedCommandSeq_ = false; lastAcceptedCommandSeq_ = 0u;",
        "status_.activeSessionId = nextNonZeroId(nextSessionId_);",
    ),
    (
        "37. I-02: accept already-submitted cycleId in submitHandoverReplayEvent",
        "const bool alreadySubmitted = (cid == status_.lastSubmittedCycleId) || ((cid - status_.lastSubmittedCycleId) > kHalfU32);",
        "const bool alreadySubmitted = false;",
    ),
    (
        "38. I-03: omit scheduling zero-counter resync in resetSession()",
        "statusSyncPending_ = status_.blynkConnected; status_.statusSyncPending = statusSyncPending_;",
        "statusSyncPending_ = false; status_.statusSyncPending = false;",
    ),
    (
        "39. I-04a: skip isValidLocalIsoTimestamp in validateTimestampProvenance",
        "return isValidEpochUtcSec(stamped.timestamp.utcEpochSec) && isValidLocalIsoTimestamp(stamped.timestamp.localIso);",
        "return isValidEpochUtcSec(stamped.timestamp.utcEpochSec);",
    ),
    (
        "40. I-04b: skip liveStatus validation at entry of observePipeline",
        "if (!isValidSystemState(liveStatus.sorterState) || !isValidCountersForBlynk(view.counters)) { return CloudError::InvalidPayload; }",
        "if (false) { return CloudError::InvalidPayload; }",
    ),
    (
        "41. M-01a: omit triggering statusSyncPending_ in connected updateLiveStatus",
        "if (status_.blynkConnected) { statusSyncPending_ = true; statusSyncCursor_ = 0u; status_.statusSyncPending = true; }",
        "if (false) { statusSyncPending_ = true; statusSyncCursor_ = 0u; status_.statusSyncPending = true; }",
    ),
    (
        "42. M-01b: omit second midElapsedUs guard inside stepOutboundWrites",
        "const uint32_t midElapsedUs = clock_.nowUs(clock_.context) - startedUs; if (midElapsedUs > config_.policy.maxTickDurationUs) { return; }",
        "const uint32_t midElapsedUs = clock_.nowUs(clock_.context) - startedUs; (void)midElapsedUs;",
    ),
    (
        "43. M-02: call abortConnect immediately when allowNetworkIo == false on WiFi drop",
        "++status_.disconnectCount; if (allowNetworkIo) { transport_.abortConnect(transport_.context, status_.currentAttemptId); } else { pendingAbort_ = true; pendingAbortAttemptId_ = status_.currentAttemptId; }",
        "++status_.disconnectCount; transport_.abortConnect(transport_.context, status_.currentAttemptId);",
    ),
    (
        "44. M-03: run stepOutboundWrites on same tick a V4 command is received",
        "hasWrittenYet_ = true; lastWriteAccumMs_ = monotonicAccumMs_; } else { stepOutboundWrites(liveStatus, startedUs, res.writesSubmittedThisTick, res.eventCompletedThisTick); }",
        "} stepOutboundWrites(liveStatus, startedUs, res.writesSubmittedThisTick, res.eventCompletedThisTick);",
    ),
    (
        "45. M-05: omit clearing currentBackoffMs on BackoffWait -> WaitingForWifi",
        "} else if (status_.blynkState == BlynkConnectionState::BackoffWait) { status_.currentBackoffMs = 0u;",
        "} else if (status_.blynkState == BlynkConnectionState::BackoffWait) {",
    ),
)


def run():
    with TemporaryDirectory(prefix="orange-stage14-mutations-") as folder:
        scratch = Path(folder)
        for directory in ("include", "src", "test/native"):
            shutil.copytree(ROOT / directory, scratch / directory, ignore=shutil.ignore_patterns("Secrets.hpp"))
        cxx = os.environ.get("CXX", "g++")
        flags = [
            cxx, "-std=c++17", "-O1", "-Wall", "-Wextra",
            "-DORANGE_SORTER_NATIVE_FSM_TEST=1",
            "-DORANGE_SORTER_NATIVE_CLASSIFICATION_TEST=1",
            "-Iinclude", "-Itest/native/support", f"-I{UNITY}",
        ]
        shared_obj = []
        for i, src in enumerate((*SHARED_SOURCES, str(UNITY / "unity.c"))):
            path = f"shared_{i}.o"
            subprocess.run([*flags, "-c", src, "-o", path], cwd=scratch, check=True)
            shared_obj.append(path)

        target = scratch / CORE
        original = target.read_text()

        def execute():
            build = subprocess.run(
                [*flags, str(CORE), *shared_obj, "-o", "probe"],
                cwd=scratch, capture_output=True, text=True,
            )
            if build.returncode:
                raise SystemExit(f"Compile failure is not a detected mutation:\n{build.stderr}")
            return subprocess.run(["./probe"], cwd=scratch, capture_output=True, text=True)

        control = execute()
        if control.returncode:
            raise SystemExit(control.stdout + control.stderr)
        print(f"Isolated control: {next(line for line in control.stdout.splitlines() if 'Tests ' in line)}",
              flush=True)

        caught = 0
        for name, before, after in MUTATIONS:
            pattern = r"\s+".join(re.escape(word) for word in before.split())
            content, count = re.subn(pattern, lambda _: after, original)
            if count != 1:
                raise SystemExit(f"{name}: expected one site, found {count}")
            try:
                target.write_text(content)
                result = execute()
            finally:
                target.write_text(original)
            failures = [line for line in result.stdout.splitlines() if ":FAIL:" in line]
            success = bool(failures and result.returncode)
            caught += success
            print(f"{name}: {'detected' if success else 'SURVIVED'} exit={result.returncode}", flush=True)
            for line in failures[:3]:
                print(f"  {line}", flush=True)
            if len(failures) > 3:
                print(f"  ... (+{len(failures) - 3} more failures)", flush=True)
        print(f"{caught}/{len(MUTATIONS)} non-equivalent mutations detected.", flush=True)
        return 0 if caught == len(MUTATIONS) else 1


if __name__ == "__main__":
    raise SystemExit(run())
