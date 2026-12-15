#!/usr/bin/env python3
"""Replay Stage 6 mutants with the same native Unity suite in temporary files."""

import hashlib
import os
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[3]
HARDWARE = ROOT / "code_hardware"
UNITY = HARDWARE / ".pio/libdeps/native/Unity/src"
PIPELINE = HARDWARE / "src/application/MeasurementAcquisition.cpp"
TEST = HARDWARE / "test/native/test_measurement_acquisition/test_main.cpp"
DRIVERS = tuple(HARDWARE / p for p in (
    "src/hardware/ColorSensor.cpp",
    "src/hardware/SizeSensor.cpp",
    "src/calibration/ColorCalibration.cpp",
    "src/calibration/Ec01Diameter.cpp",
))
MUTATIONS = (
    ("complete-and-to-or", "candidate.color.valid && candidate.size.valid",
     "candidate.color.valid || candidate.size.valid"),
    ("ignore-color-error", "diagnostic.colorStatus != ColorSensorError::Ok",
     "!diagnostic.colorStatus.has_value()"),
    ("ignore-size-error", "diagnostic.sizeStatus != SizeSensorError::Ok",
     "!diagnostic.sizeStatus.has_value()"),
    ("reuse-stale-output", """    if (candidate.color.valid && candidate.size.valid) {""",
     """    static models::FruitMeasurement previous{};
    if (candidate.color.valid && candidate.size.valid) {"""),
    ("bypass-numeric-pair", "size.estimatedDiameterMm != expectedDiameterMm", "false"),
    ("skip-profile-origin", "profile.origin != CalibrationOrigin::Synthetic",
     "profile.origin == CalibrationOrigin::Unspecified"),
    ("skip-profile-checks", "profile.profileId == 0 || !calibration::isValidSizeCalibration(profile.size)",
     "false"),
    ("drop-provenance", "candidate.provenance = {attemptProfile.profileId, attemptProfile.origin};",
     "candidate.provenance = {};"),
    ("reuse-borrowed-profile", "const AcquisitionProfile attemptProfile = profile;",
     "const AcquisitionProfile& attemptProfile = profile;"),
    ("reuse-attempt-id", "nextSequenceId_ + 1;", "nextSequenceId_;"),
    ("wrap-attempt-id-to-zero", "std::numeric_limits<uint32_t>::max() ? 1 :",
     "std::numeric_limits<uint32_t>::max() ? 0 :"),
    ("ignore-deadline", "if (elapsedMs() >= kPublicationDeadlineMs) {", "if (false) {"),
    ("publish-at-deadline", "if (elapsedMs() >= kPublicationDeadlineMs) {",
     "if (elapsedMs() > kPublicationDeadlineMs) {"),
    ("lose-elapsed-during-rollover", "return latestAtMs_ - startedAtMs_;",
     "return latestAtMs_ >= startedAtMs_ ? latestAtMs_ - startedAtMs_ : 0;"),
    ("skip-admission-reserve", "elapsedMs() > kPublicationDeadlineMs - phaseBudgetMs",
     "phaseBudgetMs > kPublicationDeadlineMs"),
    ("accept-stale-capture", "captureOffsetMs >= callStartedAtMs - startedAtMs_ && captureOffsetMs <= elapsedMs()",
     "callStartedAtMs - startedAtMs_ <= elapsedMs() && captureOffsetMs <= elapsedMs()"),
)


def replace_once(source, old, new):
    if source.count(old) != 1:
        raise RuntimeError(f"expected one matching mutation site: {old}")
    return source.replace(old, new, 1)


def digest(paths):
    return {path: hashlib.sha256(path.read_bytes()).hexdigest() for path in paths}


def main():
    common = ["-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wshadow",
              "-I", str(HARDWARE / "include"), "-I", str(HARDWARE / "test/native/support"),
              "-I", str(UNITY)]
    tracked = (PIPELINE, TEST, *TEST.parent.glob("*.hpp"), *DRIVERS,
               *sorted((HARDWARE / "include").glob("application/MeasurementAcquisition.hpp")),
               HARDWARE / "include/models/FruitMeasurement.hpp",
               HARDWARE / "test/native/test_calibration/TcsExposureModel.hpp",
               HARDWARE / "include/config/SystemConfig.hpp", HARDWARE / "include/config/HardwareConfig.hpp",
               *sorted((HARDWARE / "test/native/support").glob("*.h")))
    before_hashes = digest(tracked)
    cxx = os.getenv("CXX", "g++")
    cc = os.getenv("CC", "gcc")
    print(f"Native compiler: {cxx} {' '.join(common[:5])}; Unity compiler: {cc}")
    print("Each variant links the same Unity, Stage 5A and Stage 6 test objects.")
    count = 0
    with TemporaryDirectory(prefix="orange-stage6-mutations-") as temp_dir:
        temp = Path(temp_dir)
        unity_o = temp / "unity.o"
        subprocess.run([cc, "-I", str(UNITY), "-c", str(UNITY / "unity.c"), "-o", str(unity_o)], check=True)
        objects = [unity_o]
        for source in (*DRIVERS, TEST):
            obj = temp / f"{source.stem}.o"
            subprocess.run([cxx, *common, "-c", str(source), "-o", str(obj)], check=True)
            objects.append(obj)
        original = PIPELINE.read_text()
        control_count = None
        for label, old, new in (("control", "", ""), *MUTATIONS):
            variant = temp / "MeasurementAcquisition.cpp"
            source = replace_once(original, old, new) if old else original
            if label == "reuse-stale-output":
                source = replace_once(source, "result.calibratedColor = corrected;\n    }",
                    "result.calibratedColor = corrected;\n        previous = candidate;\n"
                    "    } else if (previous.complete) {\n        result.measurement = previous;\n    }")
            variant.write_text(source)
            binary = temp / label
            subprocess.run([cxx, *common, str(variant), *(str(obj) for obj in objects),
                            "-o", str(binary)], check=True)
            run = subprocess.run([binary], capture_output=True, text=True, timeout=15)
            summary = re.search(r"(\d+) Tests (\d+) Failures (\d+) Ignored", run.stdout)
            if not summary:
                raise RuntimeError(f"{label}: missing Unity summary, exit {run.returncode}")
            tested, failed, ignored = map(int, summary.groups())
            assertions = [line for line in run.stdout.splitlines() if ":FAIL:" in line]
            print(f"{label}: exit {run.returncode}, {summary[0]}")
            if label == "control":
                control_count = tested
                if run.returncode or failed or ignored:
                    raise RuntimeError("control failed")
                for line in run.stdout.splitlines():
                    if line.startswith("SYNTHETIC"):
                        print(line)
            elif tested != control_count or ignored:
                raise RuntimeError(f"{label}: test suite drift")
            elif run.returncode > 0 and failed and assertions:
                count += 1
                for line in assertions:
                    print(" ", line)
            else:
                print(f"SURVIVED: {label}")
    if before_hashes != digest(tracked):
        raise RuntimeError("source or tests changed during mutation replay")
    print(f"{count}/{len(MUTATIONS)} mutants rejected by assertions. Source and test hashes unchanged.")
    return 0 if count == len(MUTATIONS) else 1


if __name__ == "__main__":
    raise SystemExit(main())
