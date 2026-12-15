#!/usr/bin/env python3
"""Run independent Stage 7 mutation controls in temporary files, leaving active code intact."""

import hashlib
import os
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

PROJECT = Path(__file__).resolve().parents[3] / "code_hardware"
UNITY = PROJECT / ".pio/libdeps/native/Unity/src"
TRACKER = PROJECT / "src/application/FruitPresenceTracker.cpp"
SAMPLER = PROJECT / "src/application/UltrasonicSampler.cpp"
TEST = PROJECT / "test/native/test_fruit_presence/test_main.cpp"
ADAPTER = TEST.with_name("SamplerChecks.hpp")
DEPENDENCIES = tuple(PROJECT / path for path in (
    "src/application/MeasurementAcquisition.cpp",
    "src/hardware/SizeSensor.cpp",
    "src/calibration/Ec01Diameter.cpp",
    "src/calibration/ColorCalibration.cpp",
))

MUTANTS = (
    ("M01a-arrival-early", TRACKER, "fruit ? policy_.arrivalCount : policy_.exitCount",
     "fruit ? 1 : policy_.exitCount"),
    ("M01b-exit-early", TRACKER, "fruit ? policy_.arrivalCount : policy_.exitCount",
     "fruit ? policy_.arrivalCount : 1"),
    ("M02a-timeout-empty", TRACKER, "return PresenceEcho::Timeout;", "return PresenceEcho::EmptyRange;"),
    ("M02b-invalid-empty", TRACKER,
     "!calibration::isRatedDistanceMm(sample.distanceMm)) {\n        return PresenceEcho::Invalid;",
     "!calibration::isRatedDistanceMm(sample.distanceMm)) {\n        return PresenceEcho::EmptyRange;"),
    ("M03a-replayed-id", TRACKER,
     "sample.pingId == 0 || (lastPingId_ != 0 && !strictlyAfter(sample.pingId, lastPingId_))",
     "sample.pingId == 0"),
    ("M03b-ignore-age", TRACKER, "nowMs - sample.capturedAtMs > policy_.maxSampleAgeMs",
     "nowMs - sample.capturedAtMs > UINT32_MAX"),
    ("M04a-fruit-edge", TRACKER, "sample.distanceMm >= profile_.chamber.dMinMm",
     "sample.distanceMm > profile_.chamber.dMinMm"),
    ("M04b-empty-edge", TRACKER, "sample.distanceMm <= profile_.emptyMaxMm",
     "sample.distanceMm < profile_.emptyMaxMm"),
    ("M05a-absolute-time", TRACKER, "elapsed != 0 && elapsed < kHalfRange",
     "candidate > reference && elapsed < kHalfRange"),
    ("M05b-absolute-ping-clock", SAMPLER, "elapsedUs < config::SystemConfig::kSizePingIdleUs",
     "micros() < lastReturnUs_ || elapsedUs < config::SystemConfig::kSizePingIdleUs"),
    ("M06a-ignore-long-gap", TRACKER, "gap > policy_.maxGapMs", "gap > UINT32_MAX"),
    ("M06b-premarker-evidence", TRACKER, "view_.state = PresenceState::AwaitingExit;\n    invalidateEvidence(nowMs);",
     "view_.state = PresenceState::AwaitingExit;\n    clearEvidence();"),
    ("M07a-no-release-marker", TRACKER, "else if (view_.state == PresenceState::Occupied) {",
     "else if (false && view_.state == PresenceState::Occupied) {"),
    ("M07b-wrong-marker-id", TRACKER, "view_.cycleId != cycleId ||", "(void(cycleId), false) ||"),
    ("M08a-duplicate-exit", TRACKER, "if (view_.state == PresenceState::AwaitingExit) {\n            event",
     "if (view_.state == PresenceState::AwaitingExit || view_.state == PresenceState::Empty) {\n            event"),
    ("M08b-reset-latch", TRACKER, "    view_ = {};\n    invalidateEvidence(nowMs);",
     "    invalidateEvidence(nowMs);"),
    ("M09a-start-instead-of-end", SAMPLER,
     "    sample.status = sensor_.readDistanceMm(sample.distanceMm);\n    lastReturnUs_ = micros();",
     "    lastReturnUs_ = micros();\n    sample.status = sensor_.readDistanceMm(sample.distanceMm);"),
    ("M09b-no-idle-after-error", SAMPLER,
     "    lastReturnUs_ = micros();\n    sample.capturedAtMs = millis();",
     "    if (sample.status == hardware::SizeSensorError::Ok) { lastReturnUs_ = micros(); }\n    sample.capturedAtMs = millis();"),
    ("M09c-bypass-raw-admission", SAMPLER, "elapsedUs < config::SystemConfig::kSizePingIdleUs",
     "elapsedUs < 1u"),
    ("M10a-no-batch-return-guard", SAMPLER,
     "    const auto status = sensor_.readSize(profile, outReading);\n    lastReturnUs_ = micros();",
     "    const auto status = sensor_.readSize(profile, outReading);"),
    ("M10b-no-session-invalidation", ADAPTER, "        presence.invalidateEvidence(millis());",
     "        // Leave previous live evidence latched during hand-off."),
    ("M11a-allow-touching-ranges", TRACKER, "profile.chamber.dMaxMm < profile.emptyMinMm",
     "profile.chamber.dMaxMm <= profile.emptyMinMm"),
    ("M11b-accept-physical-label", TRACKER,
     "profile.provenance.origin == models::CalibrationOrigin::Synthetic",
     "profile.provenance.origin != models::CalibrationOrigin::Unspecified"),
    ("M11c-mismatched-profile", TRACKER, "chamber.dMaxMm == profile_.chamber.dMaxMm",
     "chamber.dMaxMm >= profile_.chamber.dMaxMm"),
)

def digest(paths):
    return {path: hashlib.sha256(path.read_bytes()).hexdigest() for path in paths}

def run():
    cxx = os.environ.get("CXX", "g++")
    cc = os.environ.get("CC", "gcc")
    flags = ["-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wshadow"]
    includes = ["-I", str(PROJECT / "include"), "-I", str(PROJECT / "test/native/support"),
                "-I", str(UNITY)]
    snapshot = digest((*DEPENDENCIES, TRACKER, SAMPLER, *TEST.parent.glob("*.*"),
                       *PROJECT.joinpath("include").rglob("*.hpp"),
                       *PROJECT.joinpath("test/native/support").glob("*.h")))
    print(f"Native C++ compiler: {cxx}; flags: {' '.join(flags)}; Unity C compiler: {cc}")
    survivors = []
    with TemporaryDirectory(prefix="orange-stage7-mutations-") as temp_dir:
        temp = Path(temp_dir)
        objects = []
        unity = temp / "unity.o"
        subprocess.run([cc, "-I", str(UNITY), "-c", str(UNITY / "unity.c"), "-o", str(unity)], check=True)
        objects.append(unity)
        for source in DEPENDENCIES:
            obj = temp / (source.stem + ".o")
            subprocess.run([cxx, *flags, *includes, "-c", str(source), "-o", str(obj)], check=True)
            objects.append(obj)
        for source in (TRACKER, SAMPLER, *sorted(TEST.parent.glob("*.*"))):
            (temp / source.name).write_bytes(source.read_bytes())
        suite = temp / "suite"
        control_count = None
        for label, target, old, new in (("control", None, None, None), *MUTANTS):
            if target:
                original = target.read_text()
                if original.count(old) != 1:
                    raise AssertionError(f"{label}: mutation site not unique")
                (temp / target.name).write_text(original.replace(old, new, 1))
            try:
                subprocess.run([cxx, *flags, *includes, str(temp / TEST.name),
                                str(temp / TRACKER.name), str(temp / SAMPLER.name),
                                *(str(obj) for obj in objects), "-o", str(suite)], check=True)
                result = subprocess.run([suite], capture_output=True, text=True, timeout=15)
            finally:
                if target:
                    (temp / target.name).write_bytes(target.read_bytes())
            summary = re.search(r"(\d+) Tests (\d+) Failures (\d+) Ignored", result.stdout)
            if not summary:
                raise AssertionError(f"{label}: missing Unity summary, exit {result.returncode}")
            tests, failed, ignored = map(int, summary.groups())
            assertions = [line for line in result.stdout.splitlines() if ":FAIL:" in line]
            print(f"{label}: exit={result.returncode}, {summary[0]}")
            if not target:
                if result.returncode or failed or ignored:
                    raise AssertionError("Control failed")
                control_count = tests
                for line in result.stdout.splitlines():
                    if line.startswith(("PRESENCE_ORACLE", "ULTRASONIC_TRACE")):
                        print(f"  {line}")
            elif tests != control_count or ignored:
                raise AssertionError(f"{label}: test count drift")
            elif result.returncode > 0 and failed and assertions:
                for line in assertions:
                    print(f"  {line}")
            elif result.returncode == 0 and not failed:
                survivors.append(label)
            else:
                raise AssertionError(f"{label}: abnormal execution exit {result.returncode}")
    if snapshot != digest(snapshot):
        raise AssertionError("Active source/test hashes changed")
    print(f"{len(MUTANTS) - len(survivors)}/{len(MUTANTS)} mutants rejected by assertions; active source/test hashes unchanged.")
    if survivors:
        raise AssertionError(f"Survivors: {survivors}")

if __name__ == "__main__":
    run()
