#!/usr/bin/env python3
"""Mutate the Stage 9 mapper in temporary files and replay the same Unity oracle."""

from hashlib import sha256
import os
from pathlib import Path
import re
import shlex
import subprocess
from tempfile import TemporaryDirectory

PROJECT = Path(__file__).resolve().parents[3] / "code_hardware"
HEADER = PROJECT / "include/classification/SortingDecision.hpp"
SOURCE = PROJECT / "src/classification/SortingDecision.cpp"
TEST = PROJECT / "test/native/test_sorting_decision/test_main.cpp"
UNITY = PROJECT / ".pio/libdeps/native/Unity/src"

BIN_W1 = "case MaturityCategory::Mentah: return TargetBin::W1_Mentah;"
BIN_W2 = "case MaturityCategory::SetengahMatang: return TargetBin::W2_SetengahMatang;"
BIN_W3 = "case MaturityCategory::Matang: return TargetBin::W3_Matang;"
GRADE_SMALL = "case SizeCategory::Kecil: return BusinessGrade::Ekonomis;"
GRADE_MEDIUM = "case SizeCategory::Sedang: return BusinessGrade::Standar;"
GRADE_LARGE = "case SizeCategory::Besar: return BusinessGrade::Premium;"
SAVE_VERSION = "    decision.modelVersion = classification.modelVersion;"
SAVE_PROFILE = "    decision.provenance = provenance;"

MUTANTS = (
    ("U01a-swap-W1-W2", SOURCE, (
        (BIN_W1, BIN_W1.replace("W1_Mentah", "W2_SetengahMatang")),
        (BIN_W2, BIN_W2.replace("W2_SetengahMatang", "W1_Mentah")),
    )),
    ("U01b-swap-W2-W3", SOURCE, (
        (BIN_W2, BIN_W2.replace("W2_SetengahMatang", "W3_Matang")),
        (BIN_W3, BIN_W3.replace("W3_Matang", "W2_SetengahMatang")),
    )),
    ("U01c-swap-W1-W3", SOURCE, (
        (BIN_W1, BIN_W1.replace("W1_Mentah", "W3_Matang")),
        (BIN_W3, BIN_W3.replace("W3_Matang", "W1_Mentah")),
    )),
    ("U02a-unknown-becomes-W1", SOURCE, (
        (BIN_W1, "case MaturityCategory::Unknown:\n        " + BIN_W1),
    )),
    ("U02b-invalid-maturity-becomes-W1", SOURCE, (
        ("default: return TargetBin::None;", "default: return TargetBin::W1_Mentah;"),
    )),
    ("U02c-invalid-size-becomes-Ekonomis", SOURCE, (
        ("default: return BusinessGrade::Unknown;", "default: return BusinessGrade::Ekonomis;"),
    )),
    ("U03a-ignore-valid-flag", SOURCE, (
        ("if (!classification.valid)", "if (false)"),
    )),
    ("U03b-categories-or-instead-of-and", SOURCE, (
        ("bin != TargetBin::None && ripeGrade != BusinessGrade::Unknown",
         "bin != TargetBin::None || ripeGrade != BusinessGrade::Unknown"),
    )),
    ("U03c-ignore-size-validation", SOURCE, (
        ("bin != TargetBin::None && ripeGrade != BusinessGrade::Unknown", "bin != TargetBin::None"),
    )),
    ("U03d-ignore-maturity-validation", SOURCE, (
        ("bin != TargetBin::None && ripeGrade != BusinessGrade::Unknown",
         "ripeGrade != BusinessGrade::Unknown"),
    )),
    ("U04-size-changes-maturity-routing", SOURCE, (
        ("decision.targetBin = bin;",
         "decision.targetBin = classification.size == SizeCategory::Kecil ? TargetBin::W1_Mentah : bin;"),
    )),
    ("U05a-swap-Ekonomis-Premium", SOURCE, (
        (GRADE_SMALL, GRADE_SMALL.replace("Ekonomis", "Premium")),
        (GRADE_LARGE, GRADE_LARGE.replace("Premium", "Ekonomis")),
    )),
    ("U05b-swap-Standar-Premium", SOURCE, (
        (GRADE_MEDIUM, GRADE_MEDIUM.replace("Standar", "Premium")),
        (GRADE_LARGE, GRADE_LARGE.replace("Premium", "Standar")),
    )),
    ("U05c-swap-Ekonomis-Standar", SOURCE, (
        (GRADE_SMALL, GRADE_SMALL.replace("Ekonomis", "Standar")),
        (GRADE_MEDIUM, GRADE_MEDIUM.replace("Standar", "Ekonomis")),
    )),
    ("U05d-Standar-for-all-ripe-sizes", SOURCE, (
        (GRADE_SMALL, GRADE_SMALL.replace("Ekonomis", "Standar")),
        (GRADE_LARGE, GRADE_LARGE.replace("Premium", "Standar")),
    )),
    ("U06a-commercial-grade-for-unripe", SOURCE, (
        ("classification.maturity == MaturityCategory::Matang",
         "classification.maturity != MaturityCategory::SetengahMatang"),
    )),
    ("U06b-commercial-grade-for-half-ripe", SOURCE, (
        ("classification.maturity == MaturityCategory::Matang",
         "classification.maturity != MaturityCategory::Mentah"),
    )),
    ("U06c-equivalent-grade-from-fixed-bin", SOURCE, (
        ("classification.maturity == MaturityCategory::Matang", "bin == TargetBin::W3_Matang"),
    )),
    ("U07a-stale-bin-persists-on-rejection", SOURCE, (
        (SAVE_PROFILE, SAVE_PROFILE + "\n    decision.targetBin = classification.targetBin;"),
    )),
    ("U07b-stale-grade-persists-on-rejection", SOURCE, (
        (SAVE_PROFILE, SAVE_PROFILE + "\n    decision.businessGrade = classification.businessGrade;"),
    )),
    ("U07c-stale-bin-injects-success", SOURCE, (
        ("decision.targetBin = bin;",
         "decision.targetBin = classification.targetBin == TargetBin::None ? bin : classification.targetBin;"),
    )),
    ("U07d-stale-grade-injects-success", SOURCE, (
        ("? ripeGrade : BusinessGrade::NotApplicable;",
         "? ripeGrade : BusinessGrade::NotApplicable;\n"
         "        if (classification.businessGrade != BusinessGrade::Unknown) {\n"
         "            decision.businessGrade = classification.businessGrade;\n        }"),
    )),
    ("U08a-lose-model-version", SOURCE, ((SAVE_VERSION, "    decision.modelVersion = nullptr;"),)),
    ("U08b-lose-profile-id", SOURCE, (
        (SAVE_PROFILE, "    decision.provenance = {0u, provenance.origin};"),
    )),
    ("U08c-lose-calibration-origin", SOURCE, (
        (SAVE_PROFILE, "    decision.provenance = {provenance.profileId, models::CalibrationOrigin::Unspecified};"),
    )),
    ("U08d-drop-metadata-on-failure", SOURCE, (
        (SAVE_VERSION + "\n" + SAVE_PROFILE + "\n    if (!classification.valid) {\n        return decision;\n    }",
         "    if (!classification.valid) {\n        return decision;\n    }\n" + SAVE_VERSION + "\n" + SAVE_PROFILE),
    )),
    ("U09a-routable-when-no-bin", HEADER, (
        ("return targetBin != models::TargetBin::None;", "return targetBin == models::TargetBin::None;"),
    )),
    ("U09b-routable-from-valid-flag-only", SOURCE, (
        ("    return decision;\n}", "    if (decision.targetBin == TargetBin::None) {\n"
                                    "        decision.targetBin = TargetBin::W1_Mentah;\n    }\n"
                                    "    return decision;\n}"),
    )),
)
EQUIVALENT = {"U06c-equivalent-grade-from-fixed-bin"}


def replaced(path, edits):
    text = path.read_text()
    for before, after in edits:
        if text.count(before) != 1:
            raise AssertionError(f"Ambiguous mutation anchor in {path.name}: {before}")
        text = text.replace(before, after, 1)
    return text


def hashes(paths):
    return {path: sha256(path.read_bytes()).hexdigest() for path in paths}


def run():
    cc = os.environ.get("CC", "gcc")
    cxx = os.environ.get("CXX", "g++")
    before = hashes((HEADER, SOURCE, TEST, PROJECT / "include/models/ClassificationResult.hpp",
                     PROJECT / "include/models/FruitMeasurement.hpp"))
    counts = None
    caught = set()
    survived = set()
    with TemporaryDirectory(prefix="orange-stage9-mutations-") as directory:
        tmp = Path(directory)
        header = tmp / "include/classification" / HEADER.name
        header.parent.mkdir(parents=True)
        mapper = tmp / SOURCE.name
        unity_obj = tmp / "unity.o"
        binary = tmp / "test_sorting_decision"
        compile_unity = [cc, f"-I{UNITY}", "-c", UNITY / "unity.c", "-o", unity_obj]
        compile_suite = [cxx, "-std=c++17", "-O1", "-Wall", "-Wextra", "-Werror", "-Wshadow",
                         f"-I{tmp / 'include'}", f"-I{PROJECT / 'include'}", f"-I{UNITY}",
                         mapper, TEST, unity_obj, "-o", binary]
        print(shlex.join(str(v) for v in compile_unity))
        print(shlex.join(str(v) for v in compile_suite))
        subprocess.run(compile_unity, check=True)
        for name, path, edits in (("control", None, ()), *MUTANTS):
            header.write_text(replaced(HEADER, edits) if path == HEADER else HEADER.read_text())
            mapper.write_text(replaced(SOURCE, edits) if path == SOURCE else SOURCE.read_text())
            subprocess.run(compile_suite, check=True)
            result = subprocess.run([binary], capture_output=True, text=True, timeout=30)
            summary = re.search(r"(\d+) Tests (\d+) Failures (\d+) Ignored", result.stdout)
            if not summary:
                raise AssertionError(f"{name}: no Unity result, exit={result.returncode}")
            tests, failed, ignored = map(int, summary.groups())
            assertions = [line for line in result.stdout.splitlines() if ":FAIL:" in line]
            print(f"{name}: exit={result.returncode}, {summary[0]}")
            if ignored or (counts is not None and tests != counts):
                raise AssertionError(f"{name}: suite drift")
            if not path:
                if result.returncode or failed:
                    raise AssertionError("Invalid mutation control")
                counts = tests
                for line in result.stdout.splitlines():
                    if line.startswith(("SORTING_ORACLE", "SORTING_STALE")):
                        print(f"  {line}")
            elif result.returncode > 0 and failed and assertions:
                caught.add(name)
                for line in assertions:
                    print(f"  {line}")
            elif result.returncode == 0 and not failed:
                survived.add(name)
            else:
                raise AssertionError(f"{name}: invalid execution status")
    if before != hashes(before):
        raise AssertionError("Active source/test hashes changed during replay")
    if survived != EQUIVALENT:
        raise AssertionError(f"Unexpected survivor set: {sorted(survived)}")
    print("U06c is equivalent because the validated mapping assigns W3 exclusively to Matang, "
          "and grade is assigned only after both categories are accepted. Invalid paths are unchanged.")
    print(f"{len(caught)}/{len(MUTANTS) - len(EQUIVALENT)} non-equivalent mutations rejected by assertions, "
          f"{len(EQUIVALENT)} equivalent, source/test hashes unchanged.")


if __name__ == "__main__":
    run()
