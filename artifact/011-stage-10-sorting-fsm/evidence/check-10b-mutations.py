#!/usr/bin/env python3
"""Use installed Unity and isolated C++ copies for Stage 10B fault mutations."""

from pathlib import Path
import os
import re
import shutil
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[3] / "code_hardware"
UNITY = ROOT / ".pio/libdeps/native/Unity/src"
CORE = Path("src/application/OrangeSorter.cpp")
SOURCES = (
    "src/application/ClassificationAdmission.cpp", "src/application/CooperativeAcquisition.cpp",
    "src/application/FruitPresenceTracker.cpp", "src/application/UltrasonicSampler.cpp",
    "src/calibration/ColorCalibration.cpp", "src/calibration/Ec01Diameter.cpp",
    "src/classification/MeasurementValidation.cpp", "src/classification/RuleBaselineClassifier.cpp",
    "src/classification/SortingDecision.cpp", "src/hardware/ColorSensor.cpp",
    "src/hardware/GateActuator.cpp", "src/hardware/SizeSensor.cpp", "src/hardware/SortingActuator.cpp",
    "test/native/test_sorting_fsm/test_main.cpp",
)
MUTATIONS = (
    ("skip selected bin", "io_->guide.commandBin(cycle_.route->targetBin)", "io_->guide.commandBin(kStandby)"),
    ("skip S2 settling", "reached(millis(), stateSinceMs_, policy.guideSettleMs) && fruitLive(millis())", "fruitLive(millis())"),
    ("permit restart without rehome consent", "permission.hardwareFault || !permission.rehome ||",
     "permission.hardwareFault ||"),
    ("ignore gate clearance before close", "exitAtMs_ && emptyLive(now) && permission.gatePathClear &&", "exitAtMs_ && emptyLive(now) &&"),
    ("ignore downstream clearance before standby", "permission.downstreamClear && emptyLive(now) && reached(now, stateSinceMs_, policy.closedAllowanceMs)", "emptyLive(now) && reached(now, stateSinceMs_, policy.closedAllowanceMs)"),
    ("discard cancelled slew by detaching", "io_->gate.holdCommand();", "io_->gate.detach();"),
    ("permit reissued attempt identity", "(lastAttemptId_ && (*cycle_.attemptId == lastAttemptId_ || *cycle_.attemptId - lastAttemptId_ > kComparableMs))", "false"),
    ("skip release marker", "if (!io_->tracker.authorizeExit(cycle_.cycleId, millis())) {", "if (false) {"),
    ("ignore late exit sample at boundary", "return reached(now, stateSinceMs_, io_->policy.releaseTimeoutMs);", "return now - stateSinceMs_ > io_->policy.releaseTimeoutMs;"),
    ("ignore model version revocation", "std::strcmp(version, cycle_.route->modelVersion) == 0 &&", ""),
    ("retain expired acquisition resource", "p.abandon(p.context);", ""),
    ("allow duplicate completion", "outcome_ = cycle_; } cycle_ = {};", "outcome_ = cycle_; }"),
    ("ignore slow classifier error", "permission.hardwareFault || late || stateDeadlineReached(returnedAt)", "permission.hardwareFault || stateDeadlineReached(returnedAt)"),
    ("accept cross-attempt timestamps", "*result->startedAtMs - attemptBeganAtMs_ <= attemptAdmittedAtMs_ - attemptBeganAtMs_ &&", ""),
    ("detect timeout only before acquisition return", "if (stateDeadlineReached(returnedAt)) { finish(CycleDisposition::Fault, CycleReason::Timeout, returnedAt);", "if (false) { finish(CycleDisposition::Fault, CycleReason::Timeout, returnedAt);"),
    ("forget commanded open when the PWM returns late", "cycle_.commandedOpen |= opened; if (!checkMotionWindow()) { return; }", "if (!checkMotionWindow()) { return; } cycle_.commandedOpen |= opened;"),
    ("attach during expired rehome", "const bool classifierReady = io_->classifier.isReady(); if (!checkMotionWindow()) {", "const bool classifierReady = io_->classifier.isReady(); if (false) {"),
    ("trust permission cached before readiness", "(rehoming && !permission.rehome) || (needsGateClear && !permission.gatePathClear) || (needsDownstreamClear && !permission.downstreamClear)", "false"),
)


def run():
    with TemporaryDirectory(prefix="orange-fsm-mutations-") as folder:
        scratch = Path(folder)
        for directory in ("include", "src", "test/native"):
            shutil.copytree(ROOT / directory, scratch / directory, ignore=shutil.ignore_patterns("Secrets.hpp"))
        cxx = os.environ.get("CXX", "g++")
        flags = [cxx, "-std=c++17", "-O1", "-Wall", "-Wextra",
                 "-DORANGE_SORTER_NATIVE_FSM_TEST=1", "-DORANGE_SORTER_NATIVE_CLASSIFICATION_TEST=1",
                 "-DORANGE_SORTER_MUTATION_QUICK=1", "-Iinclude", "-Itest/native/support", f"-I{UNITY}"]
        obj = []
        for i, src in enumerate((*SOURCES, str(UNITY / "unity.c"))):
            path = f"shared_{i}.o"
            subprocess.run([*flags, "-c", src, "-o", path], cwd=scratch, check=True)
            obj.append(path)
        target = scratch / CORE
        original = target.read_text()

        def execute():
            build = subprocess.run([*flags, str(CORE), *obj, "-o", "probe"], cwd=scratch,
                                   capture_output=True, text=True)
            if build.returncode:
                raise SystemExit(f"Compile failure is not a detected mutation:\n{build.stderr}")
            return subprocess.run(["./probe"], cwd=scratch, capture_output=True, text=True)

        control = execute()
        if control.returncode:
            raise SystemExit(control.stdout + control.stderr)
        print(f"Isolated control: {next(line for line in control.stdout.splitlines() if 'Tests ' in line)}",
              flush=True)
        print("Test subset excludes the full sequence and endurance runs. Actual integration remains included.", flush=True)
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
            for line in failures:
                print(f"  {line}", flush=True)
        print(f"{caught}/{len(MUTATIONS)} non-equivalent mutations detected.", flush=True)
        return 0 if caught == len(MUTATIONS) else 1


if __name__ == "__main__":
    raise SystemExit(run())
