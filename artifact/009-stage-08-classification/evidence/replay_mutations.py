#!/usr/bin/env python3
"""Replay Stage 8A mutants in temporary files with the native assertions and production guard probe."""

from hashlib import sha256
import importlib.util
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys
from tempfile import TemporaryDirectory

sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location(
    "stage8a_isolation", Path(__file__).with_name("check_production_isolation.py"))
isolation = importlib.util.module_from_spec(spec)
spec.loader.exec_module(isolation)

PROJECT = isolation.PROJECT
CLASS = PROJECT / "src/classification"
RULE = CLASS / "RuleBaselineClassifier.cpp"
RF = CLASS / "RandomForestClassifier.cpp"
VALIDATION = CLASS / "MeasurementValidation.cpp"
ADMISSION = PROJECT / "src/application/ClassificationAdmission.cpp"
TEST = PROJECT / "test/native/test_classification/test_main.cpp"
FIXTURE = TEST.with_name("RfChecks.hpp")
UNITY = PROJECT / ".pio/libdeps/native/Unity/src"
DEPENDENCIES = (
    PROJECT / "src/calibration/ColorCalibration.cpp",
    PROJECT / "src/calibration/Ec01Diameter.cpp",
    PROJECT / "src/application/MeasurementAcquisition.cpp",
)
SOURCE = (RULE, RF, VALIDATION, ADMISSION, TEST)
CC = os.environ.get("CC", "gcc")
CXX = isolation.CXX
CXXFLAGS = [*isolation.RELEASE_FLAGS, f"-D{isolation.FLAG}=1", f"-I{UNITY}", f"-I{CLASS}"]

MUTANTS = (
    ("M01a-bypass-rule-readiness", RULE, "if (!isReady())", "if (false)"),
    ("M01b-bypass-rf-readiness", RF, "if (!isReady())", "if (!model_.predict)"),
    ("M02a-bypass-complete-core", VALIDATION, "!measurement.complete || !measurement.color.valid",
     "!measurement.color.valid"),
    ("M02b-flags-or-instead-of-and", VALIDATION, "!measurement.color.valid || !measurement.size.valid",
     "(!measurement.color.valid && !measurement.size.valid)"),
    ("M02c-bypass-admission-complete", ADMISSION,
     "measurement.sequenceId != currentSequenceId || !measurement.complete ||",
     "measurement.sequenceId != currentSequenceId ||"),
    ("M03a-lower-bound-exclusive", RULE, "value >= band.lower", "value > band.lower"),
    ("M03b-upper-bound-inclusive", RULE, "value < band.upper", "value <= band.upper"),
    ("M03c-size-upper-exclusive", VALIDATION, "diameterMm <= bands.largeLimitMm",
     "diameterMm < bands.largeLimitMm"),
    ("M03d-unreachable-size-band", VALIDATION, "bands.minDiameterMm >= chamberMinDiameterMm && bands.maxDiameterMm <= chamberMaxDiameterMm",
     "chamberMinDiameterMm <= chamberMaxDiameterMm"),
    ("M04a-permit-overlap", RULE, "rule.maturity == rules[j].maturity || regionsOverlap(rule, rules[j])",
     "rule.maturity == rules[j].maturity || (false && regionsOverlap(rule, rules[j]))"),
    ("M04b-first-match-under-disjoint-regions", RULE,
     """            if (match != MaturityCategory::Unknown) {
                return MaturityCategory::Unknown;
            }
            match = rule.maturity;""",
     "            return rule.maturity;"),
    ("M05-unknown-to-mentah", RULE, "return match;",
     "return match == MaturityCategory::Unknown ? MaturityCategory::Mentah : match;"),
    ("M06a-admit-invalid-integer", RF, "default: return MaturityCategory::Unknown;",
     "default: return MaturityCategory::Mentah;"),
    ("M06b-decode-after-narrowing", RF, "switch (classId)", "switch (static_cast<int8_t>(classId))"),
    ("M07a-swap-fixture-feature-order", FIXTURE,
     """        observation.color.red / static_cast<float>(observation.color.clear),
        observation.size.estimatedDiameterMm / 10.0f,""",
     """        observation.size.estimatedDiameterMm / 10.0f,
        observation.color.red / static_cast<float>(observation.color.clear),"""),
    ("M07b-wrong-fixture-feature-count", FIXTURE, "recordedFeatures.data(), recordedFeatures.size()",
     "recordedFeatures.data(), recordedFeatures.size() - 1"),
    ("M08a-skip-fixture-preprocessing", FIXTURE, "observation.color.red / static_cast<float>(observation.color.clear)",
     "static_cast<float>(observation.color.red)"),
    ("M08b-truncate-fixture-rounding", FIXTURE, "std::round(observation.color.blue / 250.0f)",
     "std::floor(observation.color.blue / 250.0f)"),
    ("M09-wrong-fixture-mm-cm", FIXTURE, "observation.size.estimatedDiameterMm / 10.0f",
     "observation.size.estimatedDiameterMm / 100.0f"),
    ("M10a-stale-rule-output", RULE, "    outResult = {};\n", ""),
    ("M10b-stale-rf-output", RF, "    outResult = {};\n", ""),
    ("M10c-stage9-routing-leak", RULE, "    outResult.valid = true;",
     "    outResult.targetBin = models::TargetBin::W1_Mentah;\n    outResult.valid = true;"),
    ("M10d-size-overwrites-maturity", RULE, "outResult.maturity = maturity;",
     "outResult.maturity = static_cast<models::MaturityCategory>(size);"),
    ("M11a-bypass-profile-compatibility", VALIDATION,
     "        !sameProvenance(measurement.provenance, profile.provenance) ||\n", ""),
    ("M11b-bypass-model-profile", RF,
     "             detail::sameProvenance(model_.provenance, calibration_.provenance) &&\n", ""),
    ("M11c-bypass-schema-version", RF,
     "expectedSchemaVersion != 0 && model_.schemaVersion == expectedSchemaVersion",
     "expectedSchemaVersion != 0"),
    ("M12a-admit-expired", ADMISSION, "ageMs <= maxAgeMs", "ageMs <= kMaxComparableDurationMs"),
    ("M12b-admit-old-sequence", ADMISSION, "measurement.sequenceId != currentSequenceId",
     "measurement.sequenceId == 0"),
    ("M12c-rollover-uses-absolute-timestamps", ADMISSION, "durationMs <= nowOffsetMs",
     "*attempt.finishedAtMs >= *attempt.startedAtMs && durationMs <= nowOffsetMs"),
)
EXPECTED_EQUIVALENT = {"M04b-first-match-under-disjoint-regions"}
PRODUCTION_MUTANTS = (
    ("M13a-allow-synthetic-config-on-release", VALIDATION, "    (void)profile;\n    return false;",
     "    return profile.provenance.origin == models::CalibrationOrigin::Synthetic;"),
    ("M13b-rf-ready-without-actual-model", RF, "    return ready_;\n#else\n    return false;",
     "    return ready_;\n#else\n    return true;"),
)

def hash_files(files):
    return {path: sha256(path.read_bytes()).hexdigest() for path in files}

def checked(args):
    subprocess.run(args, check=True)

def replace_once(path, old, new):
    original = path.read_text()
    if original.count(old) != 1:
        raise AssertionError(f"{path}: mutation anchor is missing or ambiguous")
    return original.replace(old, new, 1)

def run_native(work):
    unity = work / "unity.o"
    checked([CC, f"-I{UNITY}", "-c", UNITY / "unity.c", "-o", unity])
    objects = {path: work / f"{path.stem}.o" for path in (*DEPENDENCIES, *SOURCE)}
    local_test = work / "test"
    local_test.mkdir()
    for path in TEST.parent.iterdir():
        (local_test / path.name).write_bytes(path.read_bytes())
    for source, obj in objects.items():
        build_input = local_test / TEST.name if source == TEST else source
        checked([CXX, *CXXFLAGS, "-c", build_input, "-o", obj])
    binary = work / "mutation_tests"
    mutant_obj = work / "mutant.o"
    control_test_count = None
    detected = set()
    survivors = set()
    for label, target, old, new in (("control", None, None, None), *MUTANTS):
        selected = dict(objects)
        if target:
            if target == FIXTURE:
                replacement = local_test / target.name
                source = local_test / TEST.name
                original_object = TEST
            else:
                replacement = work / target.name
                source = replacement
                original_object = target
            replacement.write_text(replace_once(target, old, new))
            try:
                checked([CXX, *CXXFLAGS, "-c", source, "-o", mutant_obj])
            finally:
                if target == FIXTURE:
                    replacement.write_bytes(target.read_bytes())
            selected[original_object] = mutant_obj
        checked([CXX, unity, *selected.values(), "-o", binary])
        result = subprocess.run([binary], text=True, capture_output=True, timeout=30)
        match = re.search(r"(\d+) Tests (\d+) Failures (\d+) Ignored", result.stdout)
        if not match:
            raise AssertionError(f"{label}: abnormal execution (exit {result.returncode})")
        cases, failures, ignored = map(int, match.groups())
        print(f"{label}: exit={result.returncode}, {match[0]}", flush=True)
        if ignored:
            raise AssertionError(f"{label}: ignored cases in replay")
        if not target:
            if result.returncode or failures:
                raise AssertionError("Control failed")
            control_test_count = cases
        elif cases != control_test_count:
            raise AssertionError(f"{label}: suite drift")
        elif result.returncode > 0 and failures:
            assertion_lines = [line for line in result.stdout.splitlines() if ":FAIL:" in line]
            if not assertion_lines:
                raise AssertionError(f"{label}: no valid assertion evidence")
            detected.add(label)
            for line in assertion_lines:
                print(f"  {line}")
        elif result.returncode == 0 and not failures:
            survivors.add(label)
        else:
            raise AssertionError(f"{label}: inconsistent run status")
    unexpected = survivors - EXPECTED_EQUIVALENT
    if unexpected or EXPECTED_EQUIVALENT - survivors:
        raise AssertionError(f"Unexpected mutation outcomes: survivors={sorted(survivors)}")
    print(f"Native variants: {len(detected)}/{len(MUTANTS)} rejected by assertions, {len(survivors)} equivalent.")
    print("M04b is equivalent for ready configurations: validation rejects intersecting RGB boxes before classification, "
          "so a valid input can never match two rules. Both loops yield the unique match or Unknown.")

def main():
    baseline = hash_files((*SOURCE, *DEPENDENCIES, *TEST.parent.glob("*.hpp"),
                           *PROJECT.joinpath("include").rglob("*.hpp")))
    print(f"Compiler flags: {shlex.join([CXX, *CXXFLAGS])}")
    with TemporaryDirectory(prefix="orange-stage8a-mutations-") as directory:
        work = Path(directory)
        run_native(work)
        control = isolation.run_probe(work)
        if control.returncode or "ISOLATION_PASS" not in control.stdout:
            raise AssertionError("Production isolation control failed")
        print(control.stdout, end="")
        for label, target, old, new in PRODUCTION_MUTANTS:
            override = work / target.name
            override.write_text(replace_once(target, old, new))
            result = isolation.run_probe(work, {target.name: override})
            if result.returncode <= 0 or "ISOLATION_FAIL" not in result.stdout:
                raise AssertionError(f"{label}: expected production isolation failure")
            print(f"{label}: exit={result.returncode}; {result.stdout.strip()}")
    if baseline != hash_files(baseline):
        raise AssertionError("Workspace source or tests changed during replay")
    print(f"2/2 production isolation variants rejected. {len(MUTANTS) + len(PRODUCTION_MUTANTS) - 1}"
          f"/{len(MUTANTS) + len(PRODUCTION_MUTANTS) - 1} non-equivalent variants detected; active hashes unchanged.")

if __name__ == "__main__":
    main()
