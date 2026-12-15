#!/usr/bin/env python3
"""Replay isolated Stage 5A mutations against the native Unity suite."""

import hashlib
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[3]
HARDWARE = ROOT / "code_hardware"
UNITY = HARDWARE / ".pio/libdeps/native/Unity/src"
TEST = HARDWARE / "test/native/test_calibration/test_main.cpp"
FIXTURES = tuple(TEST.parent.glob("*.hpp")) + tuple((HARDWARE / "test/native/support").glob("*.h"))
CONFIG = HARDWARE / "include/config/HardwareConfig.hpp"
SOURCES = tuple(HARDWARE / path for path in (
    "src/hardware/ColorSensor.cpp",
    "src/hardware/SizeSensor.cpp",
    "src/calibration/ColorCalibration.cpp",
    "src/calibration/Ec01Diameter.cpp",
))
COLOR, SIZE, REFERENCE, DIAMETER = SOURCES
MUTATIONS = (
    ("accept-stale-avalid", COLOR,
     "if ((status & kAdcValid) != 0 || batchExpired(batchStartedUs))",
     "if (batchExpired(batchStartedUs))"),
    ("accept-late-word", COLOR,
     "const auto result = readRaw(sample);\n    if (batchExpired(batchStartedUs) || detail::elapsedUs(beforeEnableUs) >= kNextEarliestUs)",
     "const auto result = readRaw(sample);\n    if (batchExpired(batchStartedUs))"),
    ("skip-blue-clipping", COLOR,
     "if (count >= kClippingLimit) {", "if (channel < 2 && count >= kClippingLimit) {"),
    ("narrow-accumulator", COLOR,
     "std::array<uint32_t, kCountFields.size()> totals", "std::array<uint16_t, kCountFields.size()> totals"),
    ("ignore-missing-byte", COLOR,
     "if (byte < 0) {\n            return false;\n        }",
     "if (byte < 0) {\n            bytes[index] = 0;\n            continue;\n        }"),
    ("ignore-cleanup-write-error", COLOR,
     "if (!writeRegister(kRegEnable, kRunningEnable) ||\n        !readRegisters(kRegEnable, &restoredEnable, 1)",
     "writeRegister(kRegEnable, kRunningEnable);\n    if (!readRegisters(kRegEnable, &restoredEnable, 1)"),
    ("skip-ping-idle", SIZE, "            !detail::waitAtLeastUs(SystemConfig::kSizePingIdleUs) ||\n", ""),
    ("ping-one-microsecond-early", SIZE, "!detail::waitAtLeastUs(SystemConfig::kSizePingIdleUs)",
     "!detail::waitAtLeastUs(SystemConfig::kSizePingIdleUs - 1)"),
    ("accept-split-side-outlier-majority", SIZE,
     "if (inWindow <= SystemConfig::kSizeSampleCount / 2)",
     "if (inWindow < 1)"),
    ("use-mean-instead-of-median", SIZE,
     "const float medianMm = distancesMm[distancesMm.size() / 2];",
     """float medianMm = 0;
    for (const float sample : distancesMm) {
        medianMm += sample;
    }
    medianMm /= distancesMm.size();"""),
    ("accept-empty-chamber", DIAMETER,
     "    outDiameterMm = 0.0f;\n",
     "    outDiameterMm = 0.0f;\n    if (distanceMm == profile.d0Mm) { return true; }\n"),
    ("treat-degrees-as-radians", DIAMETER, "0.017453292519943295", "1.0"),
    ("ignore-reference-gain", REFERENCE,
     "reference.gainX == HardwareConfig::kTcs34725NominalGainX", "reference.gainX > 0"),
)


def sha256(paths):
    return {path: hashlib.sha256(path.read_bytes()).hexdigest() for path in paths}


def main():
    inputs = (*SOURCES, TEST, *FIXTURES, CONFIG, HARDWARE / "src/hardware/detail/SamplingTime.hpp")
    original_hashes = sha256(inputs)
    cc = os.getenv("CC", "gcc")
    cxx = os.getenv("CXX", "g++")
    with TemporaryDirectory(prefix="orange-stage5-mutations-") as directory:
        temp = Path(directory)
        unity_object = temp / "unity.o"
        unity_command = [cc, "-I", str(UNITY), "-c", str(UNITY / "unity.c"), "-o", str(unity_object)]
        subprocess.run(unity_command, check=True)
        common = [cxx, "-std=c++17", "-Wall", "-Wextra", "-Werror",
                  "-I", str(HARDWARE / "include"), "-I", str(HARDWARE / "test/native/support"),
                  "-I", str(HARDWARE / "src/hardware"), "-I", str(UNITY)]
        print("Unity compiler:", cc)
        print("Native compiler:", cxx, "flags:", "-std=c++17 -Wall -Wextra -Werror")
        print("Each variant uses the same test file, Unity object and unchanged source files.")
        killed = 0
        control_test_count = None
        for label, source, before, after in (("control", None, "", ""), *MUTATIONS):
            paths = list(SOURCES)
            if source is not None:
                content = source.read_text()
                if content.count(before) != 1:
                    raise RuntimeError(f"{label}: expected one mutation site")
                variant = temp / source.name
                variant.write_text(content.replace(before, after, 1))
                paths[paths.index(source)] = variant
            executable = temp / label
            subprocess.run([*common, *(str(p) for p in paths), str(TEST),
                            str(unity_object), "-o", str(executable)], check=True)
            trial = subprocess.run([executable], capture_output=True, text=True, timeout=15)
            failures = [line for line in trial.stdout.splitlines() if ":FAIL:" in line]
            summary = next((line for line in trial.stdout.splitlines() if "Ignored" in line), "")
            if not summary:
                raise RuntimeError(f"{label}: process did not report Unity results ({trial.returncode})")
            test_count = int(summary.split()[0])
            print(f"{label}: exit {trial.returncode}, {summary}")
            for failure in failures:
                print(" ", failure)
            if label == "control":
                control_test_count = test_count
                if trial.returncode != 0 or failures:
                    raise RuntimeError("unmodified control failed")
            elif test_count != control_test_count:
                raise RuntimeError(f"{label}: suite differs from the control")
            elif trial.returncode > 0 and failures:
                killed += 1
            else:
                print(f"SURVIVED: {label}")
        # Compile the actual driver against a temporary config overlay.
        overlay = temp / "config"
        overlay.mkdir()
        config_contents = CONFIG.read_text()
        old = "kTcs34725NominalAtime = 0xEB"
        if config_contents.count(old) != 1:
            raise RuntimeError("alternate ATIME: unexpected working-tree baseline")
        (overlay / CONFIG.name).write_text(config_contents.replace(old, "kTcs34725NominalAtime = 0xF0", 1))
        executable = temp / "alternate-atime"
        subprocess.run([cxx, "-I", str(temp), *common[1:], "-Wno-unused-function",
                        "-DORANGE_STAGE5_TEST_ALTERNATE_ATIME",
                        *(str(p) for p in SOURCES), str(TEST), str(unity_object),
                        "-o", str(executable)], check=True)
        alternate = subprocess.run([executable], capture_output=True, text=True, timeout=15, check=True)
        if "1 Tests 0 Failures" not in alternate.stdout:
            raise RuntimeError("alternate ATIME: no passing driver test found")
        print("Alternate ATIME (temporary 0xF0): exit 0")
        print(alternate.stdout.strip())
    if sha256(inputs) != original_hashes:
        raise RuntimeError("working-tree source or test inputs changed during mutation verification")
    print(f"{killed}/{len(MUTATIONS)} mutants rejected by assertions. Source and test hashes unchanged.")
    return 0 if killed == len(MUTATIONS) else 1


if __name__ == "__main__":
    raise SystemExit(main())
