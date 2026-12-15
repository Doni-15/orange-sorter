#!/usr/bin/env python3
"""Use installed Unity and isolated C++ copies for Stage 15 Offline Queue fault mutations."""

from pathlib import Path
import os
import re
import shutil
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[3] / "code_hardware"
UNITY = ROOT / ".pio/libdeps/native/Unity/src"
CORE_QUEUE = Path("src/cloud/OfflineRecordQueue.cpp")
CORE_CLOUD = Path("src/cloud/CloudClient.cpp")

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
    "test/native/test_offline_queue/test_main.cpp",
)

# Each entry: (target_path, name, before, after)
MUTATIONS = (
    # --- Config & Option A budget guards ---
    (
        CORE_QUEUE,
        "1. accept capacity == 0 or > 64",
        "if (config.capacity == 0u || config.capacity > kOfflineQueueMaxCapacity)",
        "if (config.capacity > 128u)",
    ),
    (
        CORE_QUEUE,
        "2. accept invalid QueueOverflowPolicy enum",
        "if (config.overflowPolicy != QueueOverflowPolicy::RejectNewest)",
        "if (false)",
    ),
    (
        CORE_QUEUE,
        "3. allow maxStepDurationUs > 4000 us (Option A violation)",
        "config.maxStepDurationUs > config::SystemConfig::kHealthyTickUs)",
        "false)",
    ),
    # --- Cycle rollover & duplicate/stale guards ---
    (
        CORE_QUEUE,
        "4. replace modular rollover with naive ascending comparison (breaks UINT32_MAX -> 1)",
        "const uint32_t delta = candidate - reference; return delta != 0u && delta <= kHalfU32;",
        "return candidate > reference;",
    ),
    (
        CORE_QUEUE,
        "5. accept duplicate cycleId on enqueue",
        "if (cid == status_.lastSeenIntakeCycleId) { ++status_.rejectedDuplicateOrStaleCount; return QueueError::DuplicateCycle; }",
        "if (false) { ++status_.rejectedDuplicateOrStaleCount; return QueueError::DuplicateCycle; }",
    ),
    (
        CORE_QUEUE,
        "6. accept stale or out-of-order cycleId on enqueue",
        "if (!isStrictlyNewerCycleId(cid, status_.lastSeenIntakeCycleId)) { ++status_.rejectedDuplicateOrStaleCount; return QueueError::StaleOrOutOfOrderCycle; }",
        "if (false) { ++status_.rejectedDuplicateOrStaleCount; return QueueError::StaleOrOutOfOrderCycle; }",
    ),
    # --- Record integrity & timestamp preservation ---
    (
        CORE_QUEUE,
        "7. accept Rejected cycle with illegal openAccepted/chamberExit flag",
        "if (ev.disposition == application::CycleDisposition::Rejected && (ev.openAccepted || ev.commandedOpen || ev.chamberExit))",
        "if (false)",
    ),
    (
        CORE_QUEUE,
        "8. accept diameter > 150 mm or NaN on enqueue",
        "if (!ev.record.measurement.size.valid || !std::isfinite(mm) || mm <= 0.0f || mm > kMaxBlynkDiameterMm)",
        "if (!ev.record.measurement.size.valid)",
    ),
    (
        CORE_QUEUE,
        "9. skip eventUptimeMs consistency check",
        "if (ts.eventUptimeMs != ev.record.uptimeMs)",
        "if (false)",
    ),
    (
        CORE_QUEUE,
        "10. allow UptimeOnly record carrying fabricated wall-clock epoch",
        "return ts.utcEpochSec == 0 && ts.utcIso8601[0] == '\\0' && ts.localIso[0] == '\\0';",
        "return true;",
    ),
    (
        CORE_QUEUE,
        "11. corrupt reconstructed timestampIso (drop original localIso)",
        "std::memcpy(outStamped.stampedRecord.timestampIso, entry.timestamp.localIso, sizeof(outStamped.stampedRecord.timestampIso));",
        "outStamped.stampedRecord.timestampIso[0] = '\\0';",
    ),
    (
        CORE_QUEUE,
        "12. substitute replay/corrupted uptime on handover reconstruction",
        "outStamped.timestamp = entry.timestamp;",
        "outStamped.timestamp = entry.timestamp; outStamped.stage11Event.record.uptimeMs += 1000u; outStamped.timestamp.eventUptimeMs += 1000u;",
    ),
    # --- FIFO / LIFO, head/tail wraparound, off-by-one, silent overwrite, overflow diagnostics ---
    (
        CORE_QUEUE,
        "13. off-by-one capacity check (> instead of >=)",
        "if (status_.occupancy >= status_.capacity) { // Explicit RejectNewest policy:",
        "if (status_.occupancy > status_.capacity) { // Explicit RejectNewest policy:",
    ),
    (
        CORE_QUEUE,
        "14. silent overwrite of head slot instead of RejectNewest when full",
        "status_.overflowOccurred = true; ++status_.droppedOverflowCount; status_.lastRecordState = RecordDeliveryState::DroppedOverflow; return QueueError::QueueFull;",
        "slots_[status_.headIndex] = candidate; status_.hasSeenCycle = true; status_.lastSeenIntakeCycleId = cid; return QueueError::Ok;",
    ),
    (
        CORE_QUEUE,
        "15. drop overflow diagnostics (omit droppedOverflowCount increment)",
        "status_.overflowOccurred = true; ++status_.droppedOverflowCount;",
        "status_.overflowOccurred = true;",
    ),
    (
        CORE_QUEUE,
        "16. omit advancing lastSeenIntakeCycleId on overflow (double-counts retried drop)",
        "status_.lastSeenIntakeCycleId = cid; status_.lastDroppedCycleId = cid;",
        "status_.lastDroppedCycleId = cid;",
    ),
    (
        CORE_QUEUE,
        "17. wrong tail wraparound (omit modulo on enqueue)",
        "status_.tailIndex = static_cast<uint16_t>((status_.tailIndex + 1u) % status_.capacity);",
        "status_.tailIndex = static_cast<uint16_t>((status_.tailIndex + 1u) % (status_.capacity + 1u));",
    ),
    (
        CORE_QUEUE,
        "18. wrong head wraparound (wrong modulo on popHeadSlot)",
        "status_.headIndex = static_cast<uint16_t>((status_.headIndex + 1u) % status_.capacity);",
        "status_.headIndex = static_cast<uint16_t>((status_.headIndex + 2u) % status_.capacity);",
    ),
    (
        CORE_QUEUE,
        "19. FIFO turned into LIFO on handover (newer live event bypasses backlog!)",
        "if (!reconstructStampedEventRecord(slots_[status_.headIndex], handedEvent.stamped))",
        "const uint16_t newestIdx = static_cast<uint16_t>((status_.headIndex + status_.occupancy - 1u) % status_.capacity); if (!reconstructStampedEventRecord(slots_[newestIdx], handedEvent.stamped))",
    ),
    (
        CORE_QUEUE,
        "20. FIFO turned into LIFO on peekAt",
        "const uint16_t idx = static_cast<uint16_t>((status_.headIndex + offsetFromHead) % status_.capacity);",
        "const uint16_t idx = static_cast<uint16_t>((status_.headIndex + (status_.occupancy - 1u - offsetFromHead)) % status_.capacity);",
    ),
    # --- Premature dequeue, delivery honesty, reset/loss protection, ambiguous detection ---
    (
        CORE_QUEUE,
        "21. premature dequeue immediately on handover acceptance (before local completion)",
        "status_.hasInFlight = true; status_.inFlightCycleId = slots_[status_.headIndex].event.record.sequenceId;",
        "popHeadSlot(); status_.hasInFlight = false; status_.inFlightCycleId = 0u;",
    ),
    (
        CORE_QUEUE,
        "22. claim confirmed cloud delivery when transport provides NO ACK",
        "++status_.deliveryUnknownCount; status_.lastRecordState = RecordDeliveryState::DeliveryUnknown;",
        "++status_.confirmedDeliveryCount; status_.lastRecordState = RecordDeliveryState::LocallySubmitted;",
    ),
    (
        CORE_QUEUE,
        "23. silent drop when CloudClient loses pendingEvent_ on external reset",
        "status_.hasInFlight = false; status_.inFlightCycleId = 0u; hasPushedLiveStatus_ = false; ++status_.requeuedAfterLossCount;",
        "popHeadSlot(); status_.hasInFlight = false; status_.inFlightCycleId = 0u; hasPushedLiveStatus_ = false; ++status_.requeuedAfterLossCount;",
    ),
    (
        CORE_QUEUE,
        "24. omit ambiguousSubmissionCount detection after partial writes before reset",
        "if (status_.inFlightPartialWriteSeen) { ++status_.ambiguousSubmissionCount; res.ambiguousDetected = true; }",
        "if (false) { ++status_.ambiguousSubmissionCount; res.ambiguousDetected = true; }",
    ),
    (
        CORE_QUEUE,
        "25. resetSession omits clearedOnResetCount (breaks conservation accounting)",
        "status_.clearedOnResetCount += static_cast<uint64_t>(status_.occupancy);",
        "",
    ),
    # --- Latest counters, anti-starvation, pipeline single-observation, adopt safety, timing ---
    (
        CORE_QUEUE,
        "26. clobber latest counters with empty historical counters on handover",
        "handedEvent.counters = latestCounters;",
        "handedEvent.counters = {};",
    ),
    (
        CORE_QUEUE,
        "27. hand over while statusSyncPending is active (breaks reconnect storm protection)",
        "if (!cStatus.blynkConnected || cStatus.statusSyncPending)",
        "if (!cStatus.blynkConnected)",
    ),
    (
        CORE_QUEUE,
        "28. observeDisplayView fails to advance snapshotVersion on QueueFull/InvalidRecord (repeats overflow/double-count)",
        "if (err != QueueError::InvalidConfig) { // Advance snapshotVersion for every observed pipeline outcome (including QueueFull & InvalidRecord) // so high-frequency polling never double-counts the same snapshot. lastObservedSnapshotVersion_ = view.snapshotVersion; }",
        "if (err == QueueError::Ok) { lastObservedSnapshotVersion_ = view.snapshotVersion; }",
    ),
    (
        CORE_QUEUE,
        "29. adoptPendingFromCloud removes pending event from CloudClient even when queue is full",
        "if (status_.occupancy >= status_.capacity) { return QueueError::QueueFull; }",
        "if (false) { return QueueError::QueueFull; }",
    ),
    (
        CORE_QUEUE,
        "30. ignore Option A timing overrun on stepCloudReplay",
        "status_.lastStepOverrun = (elapsedUs > config_.maxStepDurationUs); res.elapsedUs = elapsedUs; res.timingOverrun = status_.lastStepOverrun;",
        "status_.lastStepOverrun = false; res.elapsedUs = elapsedUs; res.timingOverrun = false;",
    ),
    # --- Cross-boundary CloudClient mutations verified by Stage 15 suite ---
    (
        CORE_CLOUD,
        "31. cross-boundary: CloudClient replay bypasses >=100ms rate-limit guard",
        "if (hasWrittenYet_ && (monotonicAccumMs_ - lastWriteAccumMs_) < static_cast<uint64_t>(config_.policy.minWriteIntervalMs))",
        "if (false)",
    ),
    (
        CORE_CLOUD,
        "32. cross-boundary: CloudClient submitHandoverReplayEvent uses naive ascending comparison (breaks UINT32_MAX -> 1)",
        "const bool alreadySubmitted = (cid == status_.lastSubmittedCycleId) || ((cid - status_.lastSubmittedCycleId) > kHalfU32);",
        "const bool alreadySubmitted = (cid <= status_.lastSubmittedCycleId);",
    ),
    # --- Pass-1 remediation regression mutations (C-01..M-01) ---
    (
        CORE_QUEUE,
        "33. C-01: skip firstPush updateLiveStatus when online with queued event (stale CloudClient counters)",
        "if (cStatus.blynkConnected && !firstPush && !urgentLive && (cStatus.statusSyncPending || status_.hasInFlight))",
        "if (firstPush && status_.occupancy > 0u && cStatus.blynkConnected && !cStatus.statusSyncPending) { hasPushedLiveStatus_ = true; lastPushedCounters_ = latestCounters; lastPushedLiveProj_ = curProj; return; } if (cStatus.blynkConnected && !firstPush && !urgentLive && (cStatus.statusSyncPending || status_.hasInFlight))",
    ),
    (
        CORE_QUEUE,
        "34. C-02a: distinguish GuideSettling from PositioningGuide (livelocks statusSync during active sorting)",
        "case application::SystemState::GuideSettling:",
        "case application::SystemState::GuideSettling: proj.group = BlynkStatusGroup::Measuring; break;",
    ),
    (
        CORE_QUEUE,
        "35. C-02b: disable urgent Fault preemption during active statusSync/in-flight",
        "if (cStatus.blynkConnected && !firstPush && !urgentLive &&",
        "if (cStatus.blynkConnected && !firstPush &&",
    ),
    (
        CORE_QUEUE,
        "36. I-01a: omit unexpectedStatusSyncReset detection for external cloud.resetSession()",
        "if (directReinit || newSession || sessionCycleCleared || unexpectedStatusSyncReset)",
        "if (directReinit || newSession || sessionCycleCleared)",
    ),
    (
        CORE_QUEUE,
        "37. I-01b: omit directReinit & newSession detection for direct cloud.begin()",
        "if (directReinit || newSession || sessionCycleCleared || unexpectedStatusSyncReset)",
        "if (sessionCycleCleared || unexpectedStatusSyncReset)",
    ),
    (
        CORE_QUEUE,
        "38. I-01c: block offline updateLiveStatus while hasInFlight is true (stale counters on reconnect)",
        "if (cStatus.blynkConnected && !firstPush && !urgentLive && (cStatus.statusSyncPending || status_.hasInFlight))",
        "if (!firstPush && !urgentLive && (cStatus.statusSyncPending || status_.hasInFlight))",
    ),
    (
        CORE_QUEUE,
        "39. I-03a: blame Priority-1 statusSync write failure on untouched in-flight event",
        "if (cStatus.statusSyncPending) { // Priority-1 statusSync is active: failures or writes here belong to statusSync, NOT this event. inFlightPartialFailuresAtHandover_ = cStatus.partialBatchFailureCount;",
        "if (cStatus.statusSyncPending) { if (cStatus.partialBatchFailureCount > inFlightPartialFailuresAtHandover_) { ++status_.partialTransmissionCount; status_.inFlightPartialWriteSeen = true; } inFlightPartialFailuresAtHandover_ = cStatus.partialBatchFailureCount;",
    ),
    (
        CORE_QUEUE,
        "40. I-03b: omit 5th-pin statusSync transition alignment (false ambiguousSubmission)",
        "if (cStatus.submittedWriteCount <= inFlightWritesAtHandover_ + 1u)",
        "if (cStatus.submittedWriteCount <= inFlightWritesAtHandover_)",
    ),
    (
        CORE_QUEUE,
        "41. I-04a: adoptPendingFromCloud steals queue's own active in-flight event",
        "if (status_.hasInFlight) { return QueueError::CloudBusy; }",
        "if (false) { return QueueError::CloudBusy; }",
    ),
    (
        CORE_QUEUE,
        "42. I-04b: adoptPendingFromCloud omits non-destructive stale pre-check before taking from CloudClient",
        "if (!isStrictlyNewerCycleId(cStatus.lastAcceptedCycleId, status_.lastSeenIntakeCycleId)) { return QueueError::StaleOrOutOfOrderCycle; }",
        "if (false) { return QueueError::StaleOrOutOfOrderCycle; }",
    ),
    (
        CORE_QUEUE,
        "43. I-05: omit deduplicatedAtHandover dequeue on CloudError::DuplicateEvent (deadlocks backlog)",
        "popHeadSlot(); ++status_.deduplicatedAtHandoverCount; res.deduplicatedAtHandover = true;",
        "res.error = QueueError::HandoverRejected;",
    ),
    (
        CORE_QUEUE,
        "44. M-01: tryHandoverOldest overwrites prior observeDisplayView error with CloudNotConfigured",
        "if (!isCloudInitialized(cStatus)) { if (res.error == QueueError::Ok) { res.error = QueueError::CloudNotConfigured; } return; }",
        "if (!isCloudInitialized(cStatus)) { res.error = QueueError::CloudNotConfigured; return; }",
    ),
)


def run():
    with TemporaryDirectory(prefix="orange-stage15-mutations-") as folder:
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

        originals = {
            CORE_QUEUE: (scratch / CORE_QUEUE).read_text(),
            CORE_CLOUD: (scratch / CORE_CLOUD).read_text(),
        }

        def execute():
            build = subprocess.run(
                [*flags, str(CORE_QUEUE), str(CORE_CLOUD), *shared_obj, "-o", "probe"],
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
        for rel_target, name, before, after in MUTATIONS:
            target = scratch / rel_target
            original = originals[rel_target]
            pattern = r"\s+".join(re.escape(word) for word in before.split())
            content, count = re.subn(pattern, lambda _: after, original)
            if count != 1:
                raise SystemExit(f"{name}: expected one site in {rel_target}, found {count}")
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
