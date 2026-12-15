#!/usr/bin/env python3
"""Use installed Unity and isolated C++ copies for Stage 13 WiFi & NTP fault mutations."""

from pathlib import Path
import os
import re
import shutil
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[3] / "code_hardware"
UNITY = ROOT / ".pio/libdeps/native/Unity/src"
CORE = Path("src/cloud/NetworkTimeService.cpp")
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
    "src/hardware/ColorSensor.cpp",
    "src/hardware/Display.cpp",
    "src/hardware/GateActuator.cpp",
    "src/hardware/SizeSensor.cpp",
    "src/hardware/SortingActuator.cpp",
    "test/native/test_network_time/test_main.cpp",
)

MUTATIONS = (
    (
        "1. accept placeholder WiFi SSID",
        "std::strcmp(config.credentials.ssid, \"REPLACE_WITH_WIFI_SSID\") == 0)",
        "false)",
    ),
    (
        "2. allow network maxTickDurationUs > 4000 us (Option A violation)",
        "r.maxTickDurationUs == 0u || r.maxTickDurationUs > config::SystemConfig::kHealthyTickUs)",
        "r.maxTickDurationUs == 0u)",
    ),
    (
        "3. accept invalid epoch below 2024",
        "return epochUtcSec >= kMinValidEpochUtcSec && epochUtcSec < kMaxValidEpochUtcSec;",
        "return epochUtcSec < kMaxValidEpochUtcSec;",
    ),
    (
        "4. wrong local timezone offset sign (subtract instead of add)",
        "const auto dt = splitCivilFromEpochSec(epochUtcSec + offsetSec);",
        "const auto dt = splitCivilFromEpochSec(epochUtcSec - offsetSec);",
    ),
    (
        "5. corrupt leap-year calendar calculation",
        "const unsigned doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);",
        "const unsigned doy = doe - (365u * yoe);",
    ),
    (
        "6. busy-reconnect every tick during BackoffWait",
        "if ((monotonicAccumMs_ - backoffStartedAccumMs_) >= static_cast<uint64_t>(status_.currentBackoffMs)) {",
        "if (true) {",
    ),
    (
        "7. skip abortAttempt on WiFi connect timeout",
        "if ((monotonicAccumMs_ - attemptStartedAccumMs_) >= static_cast<uint64_t>(config_.retry.connectTimeoutMs)) { wifi_.abortAttempt(wifi_.context, status_.currentAttemptId);",
        "if ((monotonicAccumMs_ - attemptStartedAccumMs_) >= static_cast<uint64_t>(config_.retry.connectTimeoutMs)) {",
    ),
    (
        "8. treat WiFi Connected with zero IP (0.0.0.0) as valid connection",
        "const uint32_t ip = wifi_.readIpv4(wifi_.context); if (ip != 0u) {",
        "const uint32_t ip = wifi_.readIpv4(wifi_.context); if (true) {",
    ),
    (
        "9. ignore stale WiFi attemptId in Connecting",
        "if (reportedAttempt != status_.currentAttemptId) { ++status_.staleCallbackCount; } else if (transportSt == WifiTransportStatus::Connected)",
        "if (false) { ++status_.staleCallbackCount; } else if (transportSt == WifiTransportStatus::Connected)",
    ),
    (
        "10. omit resetting consecutiveWifiFailures upon successful connect",
        "status_.ipv4 = ip; status_.consecutiveWifiFailures = 0u;",
        "status_.ipv4 = ip;",
    ),
    (
        "11. omit stopping active NTP sync on WiFi disconnect",
        "void NetworkTimeService::enterWifiBackoff(WifiFailureReason reason) { stopActiveNtp();",
        "void NetworkTimeService::enterWifiBackoff(WifiFailureReason reason) {",
    ),
    (
        "12. invalidate wall-clock holdover whenever WiFi disconnects",
        "status_.ipv4 = 0u; status_.internetStatus = InternetReachability::Unknown; status_.lastWifiFailure = reason;",
        "status_.ipv4 = 0u; hasValidWallClock_ = false; status_.internetStatus = InternetReachability::Unknown; status_.lastWifiFailure = reason;",
    ),
    (
        "13. accept replayed/stale NTP syncSeq",
        "if (staleReq || staleSeq) { ++status_.staleCallbackCount;",
        "if (false) { ++status_.staleCallbackCount;",
    ),
    (
        "14. accept invalid NTP epoch in stepNtp",
        "} else if (!isValidEpochUtcSec(epochUtcSec)) { ++status_.invalidEpochCount;",
        "} else if (false) { ++status_.invalidEpochCount;",
    ),
    (
        "15. omit saving prevAnchor during clock correction",
        "hasPrevAnchor_ = true; prevAnchorAccumMs_ = anchorAccumMs_;",
        "hasPrevAnchor_ = false; prevAnchorAccumMs_ = anchorAccumMs_;",
    ),
    (
        "16. ignore NTP retry backoff (flood NTP requests every tick)",
        "if ((monotonicAccumMs_ - ntpBackoffStartedAccumMs_) < static_cast<uint64_t>(currentNtpBackoffMs_)) { return; }",
        "if (false) { return; }",
    ),
    (
        "17. ignore allowNetworkIo == false gate",
        "if (allowNetworkIo) { switch (status_.wifiState)",
        "if (true) { switch (status_.wifiState)",
    ),
    (
        "18. ignore transport timing overrun (> maxTickDurationUs)",
        "status_.lastTickOverrun = (elapsedUs > config_.retry.maxTickDurationUs);",
        "status_.lastTickOverrun = false;",
    ),
    (
        "19. backfill absolute timestamp for pre-sync historical event",
        "} else { // Event predates first sync or retained anchor window: never backfill/fabricate wall-clock. outTimestamp.source = TimestampSource::UptimeOnly; return NetworkError::Ok; }",
        "} else { eventUtcSec = anchorEpochUtcSec_ - static_cast<int64_t>((anchorAccumMs_ - eventAccumMs) / 1000ULL); }",
    ),
    (
        "20. accept future eventUptimeMs in resolveEventTimestamp",
        "const uint32_t eventAgeMs = nowMs - eventUptimeMs; if (eventAgeMs > kHalfU32) { return NetworkError::InvalidEventTime; }",
        "const uint32_t eventAgeMs = nowMs - eventUptimeMs; if (false) { return NetworkError::InvalidEventTime; }",
    ),
    (
        "21. falsely claim blynkConnected when WiFi connects in Stage 13",
        "updateStaleFlag(); status_.blynkConnected = false;",
        "updateStaleFlag(); status_.blynkConnected = status_.wifiConnected;",
    ),
    (
        "22. ignore syncStale aging beyond maxSyncAgeMs in updateStaleFlag",
        "status_.syncStale = status_.syncAgeMs > static_cast<uint64_t>(config_.ntp.maxSyncAgeMs);",
        "status_.syncStale = false;",
    ),
    (
        "22b. ignore live syncStale aging in status()",
        "snap.syncStale = snap.syncAgeMs > static_cast<uint64_t>(config_.ntp.maxSyncAgeMs);",
        "snap.syncStale = false;",
    ),
    (
        "23. C-01: keep shallow raw ssid pointer instead of owned ssidBuf_",
        "config_.credentials.ssid = ssidBuf_;",
        "",
    ),
    (
        "24. C-01: keep shallow raw password pointer (no null normalization)",
        "config_.credentials.password = passwordBuf_;",
        "",
    ),
    (
        "25. I-01: return stale cached status_.ntpSynchronized instead of live status()",
        "bool NetworkTimeService::isNtpSynchronized() const { return status().ntpSynchronized; }",
        "bool NetworkTimeService::isNtpSynchronized() const { return hasValidWallClock_ && !status_.syncStale; }",
    ),
    (
        "26. I-02: claim WallClockUtcSynced ignoring syncStale and NtpReachable",
        "outTimestamp.source = (status_.wifiConnected && !outTimestamp.syncStale && status_.internetStatus == InternetReachability::NtpReachable) ? TimestampSource::WallClockUtcSynced : TimestampSource::WallClockHoldover;",
        "outTimestamp.source = status_.wifiConnected ? TimestampSource::WallClockUtcSynced : TimestampSource::WallClockHoldover;",
    ),
    (
        "27. I-03: ignore autoConnectEnabled_ hold after requestDisconnect()",
        "case WifiState::Disconnected: { if (autoConnectEnabled_) {",
        "case WifiState::Disconnected: { if (true) {",
    ),
    (
        "28. I-04a: omit wifi_.abortAttempt on Connected -> MissingIp/LinkLost",
        "++status_.disconnectCount; wifi_.abortAttempt(wifi_.context, status_.currentAttemptId);",
        "++status_.disconnectCount;",
    ),
    (
        "29. I-04b: omit ntp_.stopSync upon successful NTP sync completion",
        "if (activeNtpRequestId_ != 0u) { ntp_.stopSync(ntp_.context, activeNtpRequestId_); activeNtpRequestId_ = 0u; }",
        "activeNtpRequestId_ = 0u;",
    ),
    (
        "30. I-04c: omit active transport teardown in reset()",
        "void NetworkTimeService::reset() { if (initialized_) { stopActiveNtp();",
        "void NetworkTimeService::reset() { if (false) { stopActiveNtp();",
    ),
    (
        "31. I-05a: ignore mismatched NTP reportedReqId",
        "const bool staleReq = (reportedReqId != activeNtpRequestId_);",
        "const bool staleReq = false;",
    ),
    (
        "32. I-05b: accept older reordered NTP syncSeq",
        "(syncSeq == lastAcceptedSyncSeq_ || (syncSeq - lastAcceptedSyncSeq_) > kHalfU32));",
        "(syncSeq == lastAcceptedSyncSeq_));",
    ),
    (
        "33. I-06: fall through to stepNtp() on stale Connected pollStatus",
        "if (reportedAttempt != status_.currentAttemptId) { ++status_.staleCallbackCount; break; }",
        "if (reportedAttempt != status_.currentAttemptId) { ++status_.staleCallbackCount; }",
    ),
    (
        "34. I-08: omit midElapsedUs <= maxTickDurationUs guard before stepNtp",
        "if (midElapsedUs <= config_.retry.maxTickDurationUs) { stepNtp(allowNetworkIo, res.timeSyncedThisTick); }",
        "if (true) { stepNtp(allowNetworkIo, res.timeSyncedThisTick); }",
    ),
    (
        "35. M-01: omit resetting consecutiveNtpFailures on WiFi reconnect",
        "status_.internetStatus = InternetReachability::Unknown; status_.consecutiveNtpFailures = 0u;",
        "status_.internetStatus = InternetReachability::Unknown;",
    ),
    (
        "36. M-02: skip isValidTimezoneConfig check in formatLocalIso",
        "if (!isValidEpochUtcSec(epochUtcSec) || !isValidTimezoneConfig(tz)) {",
        "if (!isValidEpochUtcSec(epochUtcSec)) {",
    ),
    (
        "37. M-03: allow ASCII space in NTP server hostname validation",
        "if (uc <= 0x20u || uc > 0x7Eu) { return false; }",
        "if (uc < 0x20u || uc > 0x7Eu) { return false; }",
    ),
)


def run():
    with TemporaryDirectory(prefix="orange-stage13-mutations-") as folder:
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
