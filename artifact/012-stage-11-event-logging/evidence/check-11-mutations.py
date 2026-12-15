#!/usr/bin/env python3
"""Use installed Unity and isolated C++ copies for Stage 11 event-logging fault mutations."""

from pathlib import Path
import os
import re
import shutil
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[3] / "code_hardware"
UNITY = ROOT / ".pio/libdeps/native/Unity/src"
CORE = Path("src/application/SortingEventLogger.cpp")
SOURCES = (
    "src/application/ClassificationAdmission.cpp",
    "src/application/CooperativeAcquisition.cpp",
    "src/application/FruitPresenceTracker.cpp",
    "src/application/OrangeSorter.cpp",
    "src/application/UltrasonicSampler.cpp",
    "src/calibration/ColorCalibration.cpp",
    "src/calibration/Ec01Diameter.cpp",
    "src/classification/MeasurementValidation.cpp",
    "src/classification/RuleBaselineClassifier.cpp",
    "src/classification/SortingDecision.cpp",
    "src/hardware/ColorSensor.cpp",
    "src/hardware/GateActuator.cpp",
    "src/hardware/SizeSensor.cpp",
    "src/hardware/SortingActuator.cpp",
    "test/native/test_event_logging/test_main.cpp",
)

MUTATIONS = (
    # 1. Wrong CSV field ordering (swap G and B channels)
    (
        "wrong CSV field ordering (swap g/b)",
        "static_cast<unsigned>(c.red), static_cast<unsigned>(c.green), static_cast<unsigned>(c.blue), static_cast<unsigned>(c.clear)); } else { w.appendStr(\",,,,\");",
        "static_cast<unsigned>(c.red), static_cast<unsigned>(c.blue), static_cast<unsigned>(c.green), static_cast<unsigned>(c.clear)); } else { w.appendStr(\",,,,\");",
    ),
    # 2. Wrong mm -> cm unit conversion in CSV
    (
        "wrong mm/cm conversion in CSV",
        "static_cast<double>(s.rawDistanceMm), static_cast<double>(s.estimatedDiameterMm), static_cast<double>(s.estimatedDiameterMm / 10.0f));",
        "static_cast<double>(s.rawDistanceMm), static_cast<double>(s.estimatedDiameterMm), static_cast<double>(s.estimatedDiameterMm * 10.0f));",
    ),
    # 3. Missing field in CSV (drop one separator on absent RGBC)
    (
        "missing field in CSV on absent color",
        "w.appendStr(\",,,,\");",
        "w.appendStr(\",,,\");",
    ),
    # 4. Accept incomplete measurement in validateEventRecord (single source of truth)
    (
        "accept invalid incomplete measurement",
        "if (!m.complete || !m.color.valid || !m.size.valid || m.sequenceId != *event.attemptId ||",
        "if (!m.color.valid || !m.size.valid || m.sequenceId != *event.attemptId ||",
    ),
    # 5. Accept non-finite (NaN/Inf) diameter in validateEventRecord
    (
        "accept NaN diameter in validateEventRecord",
        "!std::isfinite(m.size.estimatedDiameterMm) || m.size.estimatedDiameterMm <= 0.0f || m.size.estimatedDiameterMm > HardwareConfig::kHcSr04RatedMaxDistanceMm) { return EventLogError::InvalidRecord;",
        "m.size.estimatedDiameterMm <= 0.0f || m.size.estimatedDiameterMm > HardwareConfig::kHcSr04RatedMaxDistanceMm) { return EventLogError::InvalidRecord;",
    ),
    # 6. Treat Fault as Success in formatter
    (
        "treat Fault disposition as SUCCESS",
        "case CycleDisposition::Fault: return \"FAULT\";",
        "case CycleDisposition::Fault: return \"SUCCESS\";",
    ),
    # 7. Accept Success with non-None reason in validateEventRecord
    (
        "accept Success with failure reason",
        "if (event.disposition == CycleDisposition::Success) { if (event.reason != CycleReason::None) { return EventLogError::InvalidRecord; }",
        "if (event.disposition == CycleDisposition::Success) { if (false) { return EventLogError::InvalidRecord; }",
    ),
    # 8. Claim gateReleased without chamberExit (treat target/open as physical release)
    (
        "allow gateReleased without chamberExit in validateEventRecord",
        "rec.gateReleased != (event.commandedOpen && event.chamberExit)) { return EventLogError::InvalidRecord;",
        "false) { return EventLogError::InvalidRecord;",
    ),
    # 9. Ignore stale/future measurement timestamp
    (
        "ignore future/stale color timestamp in validateEventRecord",
        "if (!elapsedWithinHalfRange(rec.uptimeMs, m.color.capturedAtMs) || !elapsedWithinHalfRange(rec.uptimeMs, m.size.capturedAtMs) ||",
        "if (!elapsedWithinHalfRange(rec.uptimeMs, m.size.capturedAtMs) ||",
    ),
    # 10. Ignore mismatched route provenance metadata
    (
        "ignore mismatched route provenance metadata",
        "outcome.route->provenance.profileId != outcome.measurement->provenance.profileId || outcome.route->provenance.origin != outcome.measurement->provenance.origin)",
        "outcome.route->provenance.origin != outcome.measurement->provenance.origin)",
    ),
    # 11. Accept duplicate cycleId
    (
        "accept duplicate cycleId",
        "if (delta == 0u || delta > kHalfU32) { return EventLogError::DuplicateCycle; }",
        "if (false) { return EventLogError::DuplicateCycle; }",
    ),
    # 12. Treat CSV truncation as Ok
    (
        "treat CSV buffer truncation as Ok",
        "if (event.hasClassification) { w.appendCsvEscaped(rec.classification.modelVersion); } w.appendChar('\\n'); if (w.overflow) { outBuffer[0] = '\\0'; outLength = 0u; return EventLogError::BufferTooSmall; }",
        "if (event.hasClassification) { w.appendCsvEscaped(rec.classification.modelVersion); } w.appendChar('\\n'); if (false) { outBuffer[0] = '\\0'; outLength = 0u; return EventLogError::BufferTooSmall; }",
    ),
    # 13. Ignore sink write failure (0 or oversize write)
    (
        "ignore sink write failure (0/oversize)",
        "if (wrote == 0u || wrote > chunk) { return EventLogError::SinkError; }",
        "if (false) { return EventLogError::SinkError; }",
    ),
    # 14. Ignore sink not-ready in flushBuffer
    (
        "ignore sink unavailable in flushBuffer",
        "if (!hasPending()) { return EventLogError::Ok; } if (!sink_.bound() || !sink_.ready(sink_.context)) { return EventLogError::SinkUnavailable; }",
        "if (!hasPending()) { return EventLogError::Ok; } if (!sink_.bound()) { return EventLogError::SinkUnavailable; }",
    ),
    # 15. Release pending outcome before transfer completes
    (
        "release pending outcome on partial write",
        "written_ += wrote; if (written_ < length_) { return EventLogError::PartialWrite; }",
        "written_ += wrote;",
    ),
    # 16. Consume OrangeSorter::takeOutcome before checking sink TX space
    (
        "takeOutcome from OrangeSorter when TX buffer full",
        "if (sink_.availableForWrite(sink_.context) == 0u) { return EventLogError::PartialWrite; }",
        "if (false) { return EventLogError::PartialWrite; }",
    ),
    # 17. Format absent guideCommandDeg as 0.0 instead of empty
    (
        "format absent guideCommandDeg as 0.0 instead of empty",
        "if (event.hasGuideCommandDeg) { w.appendFmt(\"%.1f,\", static_cast<double>(normalizeTenthsZero(rec.servoS2AngleDeg))); } else { w.appendChar(','); }",
        "if (event.hasGuideCommandDeg) { w.appendFmt(\"%.1f,\", static_cast<double>(normalizeTenthsZero(rec.servoS2AngleDeg))); } else { w.appendStr(\"0.0,\"); }",
    ),
    # 18. Omit RFC-4180 CSV escaping
    (
        "omit RFC-4180 CSV escaping for comma/quote",
        "if (!needsQuote) { return appendStr(s); }",
        "if (true) { return appendStr(s); }",
    ),
    # 19. Wrong mm -> cm conversion in EventLine
    (
        "wrong mm/cm conversion in EventLine",
        "w.appendFmt(\"%.2fmm(%.2fcm)\", static_cast<double>(s.estimatedDiameterMm), static_cast<double>(s.estimatedDiameterMm / 10.0f));",
        "w.appendFmt(\"%.2fmm(%.2fcm)\", static_cast<double>(s.estimatedDiameterMm), static_cast<double>(s.estimatedDiameterMm * 10.0f));",
    ),
    # 20. Fabricate 0,0,0,0 instead of -- for missing RGBC in EventLine
    (
        "fabricate 0,0,0,0 instead of -- for missing color in EventLine",
        "static_cast<unsigned>(c.clear)); } else { w.appendStr(\"--\"); } w.appendStr(\" d=\");",
        "static_cast<unsigned>(c.clear)); } else { w.appendStr(\"0,0,0,0\"); } w.appendStr(\" d=\");",
    ),
    # 21. Swap green/blue channels in EventLine
    (
        "wrong RGB ordering (swap g/b) in EventLine",
        "w.appendFmt(\"%u,%u,%u,%u\", static_cast<unsigned>(c.red), static_cast<unsigned>(c.green), static_cast<unsigned>(c.blue), static_cast<unsigned>(c.clear));",
        "w.appendFmt(\"%u,%u,%u,%u\", static_cast<unsigned>(c.red), static_cast<unsigned>(c.blue), static_cast<unsigned>(c.green), static_cast<unsigned>(c.clear));",
    ),
    # 22. Allow queueCsvHeader on EventLine format
    (
        "allow queueCsvHeader on EventLine logger",
        "if (!configValid(config_) || config_.format != EventLogFormat::CsvRow) { return EventLogError::InvalidConfig; }",
        "if (!configValid(config_)) { return EventLogError::InvalidConfig; }",
    ),
    # 23. Omit sub-tenth negative zero display guard (-0.04f -> -0.0)
    (
        "omit sub-tenth negative zero display guard",
        "return (std::fabs(v) < 0.05f) ? 0.0f : v;",
        "return (v == 0.0f) ? 0.0f : v;",
    ),
)


def run():
    with TemporaryDirectory(prefix="orange-stage11-mutations-") as folder:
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
