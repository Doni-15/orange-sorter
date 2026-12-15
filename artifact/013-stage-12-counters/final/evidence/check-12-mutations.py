#!/usr/bin/env python3
"""Use installed Unity and isolated C++ copies for Stage 12 counter & pipeline fault mutations."""

from pathlib import Path
import os
import re
import shutil
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[3] / "code_hardware"
UNITY = ROOT / ".pio/libdeps/native/Unity/src"
COUNTERS_SRC = Path("src/application/SortingCounters.cpp")
PIPELINE_SRC = Path("src/application/SortingOutcomePipeline.cpp")
SHARED_SOURCES = (
    "src/application/ClassificationAdmission.cpp",
    "src/application/CooperativeAcquisition.cpp",
    "src/application/FruitPresenceTracker.cpp",
    "src/application/OrangeSorter.cpp",
    "src/application/SortingEventLogger.cpp",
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
    "test/native/test_counters/test_main.cpp",
)

# Each entry: (target_path, name, before, after)
MUTATIONS = (
    # --- SortingCounters.cpp mutations ---
    (
        COUNTERS_SRC,
        "1. increment category before confirmed exit",
        "event.openAccepted && event.chamberExit && event.hasMeasurement && event.hasClassification &&",
        "event.hasMeasurement && event.hasClassification &&",
    ),
    (
        COUNTERS_SRC,
        "2. treat Timeout fault without exit as confirmed exit",
        "event.openAccepted && event.chamberExit && event.hasMeasurement && event.hasClassification &&",
        "event.openAccepted && (event.chamberExit || event.reason == CycleReason::Timeout) && event.hasMeasurement && event.hasClassification &&",
    ),
    (
        COUNTERS_SRC,
        "3. ignore mismatched guide angle on fault after exit",
        "if (expectedDeg && std::fabs(event.record.servoS2AngleDeg - *expectedDeg) <= kGuideAngleMatchTolDeg)",
        "if (true)",
    ),
    (
        COUNTERS_SRC,
        "4. wrong category mapping (Mentah -> SetengahMatang)",
        "if (bin == TargetBin::W1_Mentah && mat == MaturityCategory::Mentah) { return CounterBucket::Mentah; }",
        "if (bin == TargetBin::W1_Mentah && mat == MaturityCategory::Mentah) { return CounterBucket::SetengahMatang; }",
    ),
    (
        COUNTERS_SRC,
        "5. wrong category mapping (Matang -> Mentah)",
        "if (bin == TargetBin::W3_Matang && mat == MaturityCategory::Matang) { return CounterBucket::Matang; }",
        "if (bin == TargetBin::W3_Matang && mat == MaturityCategory::Matang) { return CounterBucket::Mentah; }",
    ),
    (
        COUNTERS_SRC,
        "6. accept invalid event in SortingCounters",
        "if (validateEventRecord(event) != EventLogError::Ok) { return CounterError::InvalidEvent; }",
        "if (false) { return CounterError::InvalidEvent; }",
    ),
    (
        COUNTERS_SRC,
        "7. accept duplicate cycleId increment",
        "if (delta == 0u) { return CounterError::DuplicateCycle; }",
        "if (false) { return CounterError::DuplicateCycle; }",
    ),
    (
        COUNTERS_SRC,
        "8. accept stale / out-of-order cycleId",
        "if (delta > kHalfU32) { return CounterError::StaleOrOutOfOrderCycle; }",
        "if (false) { return CounterError::StaleOrOutOfOrderCycle; }",
    ),
    (
        COUNTERS_SRC,
        "9. allow counter overflow wrap-around to zero",
        "if (bucketValue(snapshot_, bucket) == kMaxU32) { return CounterError::CounterOverflow; }",
        "if (false) { return CounterError::CounterOverflow; }",
    ),
    (
        COUNTERS_SRC,
        "10. misclassify Fault after confirmed exit as Invalid (lost count)",
        "if ((event.disposition == CycleDisposition::Success || event.disposition == CycleDisposition::Fault) &&",
        "if ((event.disposition == CycleDisposition::Success) &&",
    ),
    (
        COUNTERS_SRC,
        "11. equate Fault after confirmed exit with completedSuccessCycles",
        "const bool completedCycle = (event.disposition == CycleDisposition::Success);",
        "const bool completedCycle = confirmedExit;",
    ),
    (
        COUNTERS_SRC,
        "12. falsely claim physicalArrivalConfirmed from confirmed exit",
        "outUpdate.faultAfterExit = faultAfterExit; outUpdate.physicalArrivalConfirmed = false; return CounterError::Ok;",
        "outUpdate.faultAfterExit = faultAfterExit; outUpdate.physicalArrivalConfirmed = confirmedExit; return CounterError::Ok;",
    ),
    (
        COUNTERS_SRC,
        "13. accept impossible Rejected with openAccepted/commandedOpen/chamberExit (C-02)",
        "if (event.disposition == CycleDisposition::Rejected && (event.openAccepted || event.commandedOpen || event.chamberExit)) { return CounterError::InvalidEvent; }",
        "if (false) { return CounterError::InvalidEvent; }",
    ),
    # --- SortingOutcomePipeline.cpp mutations ---
    (
        PIPELINE_SRC,
        "14. consume new outcome while logger still pending (break backpressure)",
        "if (logger_.hasPending()) { const auto err = logger_.pump(); return {false, false, CounterError::Ok, {}, err, displayDirty_}; }",
        "if (false) { const auto err = logger_.pump(); return {false, false, CounterError::Ok, {}, err, displayDirty_}; }",
    ),
    (
        PIPELINE_SRC,
        "15. takeOutcome from OrangeSorter when TX buffer full",
        "if (sink_.availableForWrite(sink_.context) == 0u) { return {false, false, CounterError::Ok, {}, EventLogError::PartialWrite, displayDirty_}; }",
        "if (false) { return {false, false, CounterError::Ok, {}, EventLogError::PartialWrite, displayDirty_}; }",
    ),
    (
        PIPELINE_SRC,
        "16. ignore sink not-ready before takeOutcome",
        "if (!sink_.bound() || !sink_.ready(sink_.context)) { return {false, false, CounterError::Ok, {}, EventLogError::SinkUnavailable, displayDirty_}; }",
        "if (!sink_.bound()) { return {false, false, CounterError::Ok, {}, EventLogError::SinkUnavailable, displayDirty_}; }",
    ),
    (
        PIPELINE_SRC,
        "17. omit invalid config guard in poll() (premature takeOutcome)",
        "PipelineStepResult SortingOutcomePipeline::poll(OrangeSorter& sorter) { if (!configValid(logConfig_)) { return {false, false, CounterError::Ok, {}, EventLogError::InvalidConfig, displayDirty_}; }",
        "PipelineStepResult SortingOutcomePipeline::poll(OrangeSorter& sorter) { if (false) { return {false, false, CounterError::Ok, {}, EventLogError::InvalidConfig, displayDirty_}; }",
    ),
    (
        PIPELINE_SRC,
        "18. allow ingest while logger pending (double/competing ingest)",
        "if (logger_.hasPending()) { return {false, false, CounterError::Ok, {}, EventLogError::Busy, displayDirty_}; }",
        "if (false) { return {false, false, CounterError::Ok, {}, EventLogError::Busy, displayDirty_}; }",
    ),
    (
        PIPELINE_SRC,
        "19. bypass CounterOverflow check into logger_.accept() (real split-brain)",
        "if (check != CounterError::Ok) { if (check == CounterError::CounterOverflow)",
        "if (check != CounterError::Ok && check != CounterError::CounterOverflow) { if (check == CounterError::CounterOverflow)",
    ),
    (
        PIPELINE_SRC,
        "20. omit displayDirty flag after counter update (stale OLED snapshot)",
        "lastEvent_ = event; ++snapshotVersion_; displayDirty_ = true;",
        "lastEvent_ = event; ++snapshotVersion_; displayDirty_ = false;",
    ),
    (
        PIPELINE_SRC,
        "21. permit full ~92ms OLED flush during armed SystemState::Idle (C-01a Option A violation)",
        "return sensorBusIdle && (state == SystemState::Hold || state == SystemState::Fault);",
        "return sensorBusIdle && (state == SystemState::Idle || state == SystemState::Hold || state == SystemState::Fault);",
    ),
    (
        PIPELINE_SRC,
        "22. permit full ~92ms OLED flush in Fault while sensor bus is active (C-01b)",
        "return sensorBusIdle && (state == SystemState::Hold || state == SystemState::Fault);",
        "return (state == SystemState::Hold || state == SystemState::Fault);",
    ),
    (
        PIPELINE_SRC,
        "23. ignore isOnline transition when displayDirty_ is false (I-01)",
        "const bool needsSync = displayDirty_ || !lastSyncedOnline_.has_value() || *lastSyncedOnline_ != isOnline;",
        "const bool needsSync = displayDirty_;",
    ),
    (
        PIPELINE_SRC,
        "24. clear displayDirty even when OLED render fails",
        "if (err == hardware::DisplayError::Ok) { displayDirty_ = false;",
        "displayDirty_ = false; if (err == hardware::DisplayError::Ok) {",
    ),
    (
        PIPELINE_SRC,
        "25. omit counters_.reset() during resetSession()",
        "void SortingOutcomePipeline::resetSession() { counters_.reset(); logger_.resetSession();",
        "void SortingOutcomePipeline::resetSession() { logger_.resetSession();",
    ),
    (
        PIPELINE_SRC,
        "26. omit logger_.resetSession() during resetSession()",
        "void SortingOutcomePipeline::resetSession() { counters_.reset(); logger_.resetSession();",
        "void SortingOutcomePipeline::resetSession() { counters_.reset();",
    ),
)


def run():
    with TemporaryDirectory(prefix="orange-stage12-mutations-") as folder:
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
            COUNTERS_SRC: (scratch / COUNTERS_SRC).read_text(),
            PIPELINE_SRC: (scratch / PIPELINE_SRC).read_text(),
        }

        def execute():
            build = subprocess.run(
                [*flags, str(COUNTERS_SRC), str(PIPELINE_SRC), *shared_obj, "-o", "probe"],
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
