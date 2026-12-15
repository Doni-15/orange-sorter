#!/usr/bin/env python3
"""Compile and test one isolated source mutation at a time with installed Unity."""

from pathlib import Path
import os
import re
import shlex
import shutil
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[3] / "code_hardware"
UNITY = ROOT / ".pio/libdeps/native/Unity/src"
TEST = Path("test/native/test_cooperative_acquisition/test_main.cpp")
SOURCES = (
    "src/application/CooperativeAcquisition.cpp",
    "src/application/UltrasonicSampler.cpp",
    "src/hardware/ColorSensor.cpp",
    "src/hardware/SizeSensor.cpp",
    "src/calibration/ColorCalibration.cpp",
    "src/calibration/Ec01Diameter.cpp",
)

MUTATIONS = [
    ("fault can consume an RGBC word", SOURCES[0],
     "if (duration > lastTiming_)", "if (duration > lastTiming_ && duration != TickTiming::Contain)"),
    ("fault allowance permits release", "include/application/AcquisitionTiming.hpp",
     "return releaseInhibited && s1HoldingValidated && s2Stationary;",
     "return s1HoldingValidated && s2Stationary;"),
    ("exclusive upper exposure window becomes inclusive", SOURCES[2],
     "end - beforeEnableUs_ >= kNextEarliestUs", "end - beforeEnableUs_ > kNextEarliestUs"),
    ("start presence while color owns the sensor", SOURCES[1],
     "if (measurementReserved_ || owner_ == Owner::Batch)",
     "if (owner_ == Owner::Batch)"),
    ("remove minimum ping guard", SOURCES[1],
     "static_cast<uint32_t>(micros()) - lastReturnUs_ < SystemConfig::kSizePingIdleUs",
     "static_cast<uint32_t>(micros()) - lastReturnUs_ == UINT32_MAX"),
    ("old ECHO edge accepted", "include/hardware/detail/EchoCapture.hpp",
     "generation != generation_ || atUs - triggerEndUs_",
     "atUs - triggerEndUs_"),
    ("cancellation does not schedule restore", SOURCES[0],
     "color_.cancelAveraged();", ""),
    ("publication allowed at elapsed limit", SOURCES[0],
     ">= SystemConfig::kMeasurementPublicationDeadlineMs",
     "> SystemConfig::kMeasurementPublicationDeadlineMs"),
    ("stop asserted mid-transfer ignored", SOURCES[0],
     "late || after.stopRequested || lastTiming_ != TickTiming::Healthy",
     "late || lastTiming_ != TickTiming::Healthy"),
    ("cleanup time excluded on cancelled ticks", SOURCES[0],
     "if (duration > lastTiming_)", "if (duration > lastTiming_ && result_.error != AcquisitionError::Cancelled)"),
    ("Wire starts after tick budget exhausted", SOURCES[0],
     "if (admission != TickTiming::Healthy)", "if (false)"),
    ("restore left pending after an observed overrun", SOURCES[0],
     "if (lastTiming_ == TickTiming::Overrun) { stop(AcquisitionError::TimingViolation, after.hold, false);",
     "if (false) { stop(AcquisitionError::TimingViolation, after.hold, false);"),
    ("fault gap allowed from the previous unrelated phase", "include/application/AcquisitionTiming.hpp",
     "heldColor && heldColor_", "heldColor"),
]


def verify():
    with TemporaryDirectory(prefix="orange-10a-mutations-") as directory:
        scratch = Path(directory)
        for name in ("include", "src", "test/native"):
            shutil.copytree(ROOT / name, scratch / name, ignore=shutil.ignore_patterns("Secrets.hpp"))
        cmd = [
            os.environ.get("CXX", "g++"), "-std=c++17", "-Wall", "-Wextra",
            "-Iinclude", "-Itest/native/support", f"-I{UNITY}",
            str(TEST), *SOURCES, str(UNITY / "unity.c"), "-o", "probe",
        ]
        print(shlex.join(cmd), flush=True)

        def run():
            subprocess.run(cmd, cwd=scratch, check=True, capture_output=True, text=True)
            return subprocess.run(["./probe"], cwd=scratch, capture_output=True, text=True)

        control = run()
        if control.returncode != 0:
            raise SystemExit(control.stdout + control.stderr)
        print("Control:", next(line for line in control.stdout.splitlines() if "Tests " in line), flush=True)
        caught = 0
        for name, relative, before, after in MUTATIONS:
            path = scratch / relative
            original = path.read_text()
            pattern = r"\s+".join(re.escape(piece) for piece in before.split())
            mutated, replacements = re.subn(pattern, lambda _: after, original)
            if not replacements:
                raise SystemExit(f"Mutation target is missing: {name}")
            path.write_text(mutated)
            try:
                result = run()
            except subprocess.CalledProcessError as error:
                raise SystemExit(error.stderr or str(error)) from error
            finally:
                path.write_text(original)
            failures = [line for line in result.stdout.splitlines() if ":FAIL:" in line]
            print(f"{name}: {'detected' if failures else 'SURVIVED'} (exit {result.returncode})",
                  flush=True)
            for failure in failures:
                print(f"  {failure}", flush=True)
            caught += bool(failures and result.returncode != 0)
        print(f"{caught}/{len(MUTATIONS)} mutations detected by behavioral assertions")
        return 0 if caught == len(MUTATIONS) else 1


if __name__ == "__main__":
    raise SystemExit(verify())
