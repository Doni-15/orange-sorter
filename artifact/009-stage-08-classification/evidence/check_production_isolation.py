#!/usr/bin/env python3
"""Verify Stage 8A fixture exclusion using a non-native host probe and ESP32 build outputs."""

import argparse
import configparser
import os
from pathlib import Path
import shlex
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[3]
PROJECT = ROOT / "code_hardware"
CLASSIFICATION = PROJECT / "src/classification"
BUILD = PROJECT / ".pio/build/esp32doit-devkit-v1"
FLAG = "ORANGE_SORTER_NATIVE_CLASSIFICATION_TEST"
CXX = os.environ.get("CXX", "g++")
RELEASE_FLAGS = ["-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wshadow", f"-I{PROJECT / 'include'}"]

PROBE = r'''
#include <cstdio>
#include <cstring>

#include "classification/RandomForestClassifier.hpp"
#include "classification/RuleBaselineClassifier.hpp"
#include "config/HardwareConfig.hpp"

using namespace orange_sorter;
using namespace orange_sorter::classification;
using namespace orange_sorter::models;

int main() {
    constexpr auto atime = config::HardwareConfig::kTcs34725NominalAtime;
    constexpr auto gain = config::HardwareConfig::kTcs34725NominalGainX;
    constexpr ClassifierCalibration profile{
        {31, CalibrationOrigin::Synthetic},
        {{0, 0, 0, 0, true, 0}, atime, gain},
        {{1000, 1000, 1000, 1000, true, 0}, atime, gain},
        {165, 0, 65, 155},
    };
    constexpr RuleBaselineConfig settings{
        profile, {30, 50, 80, 90},
        {{{MaturityCategory::Mentah, {{{0, .25}, {0, 1}, {0, 1}}}},
          {MaturityCategory::SetengahMatang, {{{.25, .5}, {0, 1}, {0, 1}}}},
          {MaturityCategory::Matang, {{{.75, 1}, {0, 1}, {0, 1}}}}}},
        "SYNTHETIC_RULE_ISOLATION_PROBE",
    };
    const RandomForestClassifier rf;
    const RuleBaselineClassifier rule(settings);
    const FruitMeasurement input{9, {125, 400, 200, 800, true, 10},
                                 {100, 65, true, 20}, true, profile.provenance};
    const IClassifier* choices[]{&rf, &rule};
    for (const auto* classifier : choices) {
        ClassificationResult dirty{MaturityCategory::Matang, SizeCategory::Besar, TargetBin::W3_Matang,
                                   BusinessGrade::Premium, true, "STALE_DECISION"};
        if (classifier->isReady()) {
            std::puts("ISOLATION_FAIL: classifier declared ready on non-native build");
            return 1;
        }
        if (classifier->classify(input, dirty) != ClassifierError::ModelNotReady || dirty.valid ||
            dirty.maturity != MaturityCategory::Unknown || dirty.size != SizeCategory::Unknown ||
            dirty.targetBin != TargetBin::None || dirty.businessGrade != BusinessGrade::Unknown ||
            std::strcmp(dirty.modelVersion, "UNINITIALIZED") != 0 ||
            std::strcmp(classifier->modelVersion(), "UNINITIALIZED") != 0) {
            std::puts("ISOLATION_FAIL: non-native classifier emitted unsafe result");
            return 2;
        }
    }
    std::puts("ISOLATION_PASS: RF unavailable and synthetic Rule configuration rejected on non-native build");
}
'''

def invoke(args, *, check=True):
    print(shlex.join(str(v) for v in args), flush=True)
    return subprocess.run(args, capture_output=True, text=True, check=check)

def run_probe(work, overrides=None):
    overrides = overrides or {}
    probe = work / "isolation_probe.cpp"
    binary = work / "isolation_probe"
    probe.write_text(PROBE)
    sources = [overrides.get(path.name, path) for path in sorted(CLASSIFICATION.glob("*.cpp"))]
    dependencies = sorted((PROJECT / "src/calibration").glob("*.cpp"))
    invoke([CXX, *RELEASE_FLAGS, f"-I{CLASSIFICATION}", probe, *sources, *dependencies, "-o", binary])
    return invoke([binary], check=False)

def audit_build(nm):
    config = configparser.ConfigParser(interpolation=None)
    config.read(PROJECT / "platformio.ini")
    owners = [(section, key) for section in config.sections() for key, value in config[section].items() if FLAG in value]
    assert owners == [("env:native", "build_flags")], owners
    assert "test" not in config["env:esp32doit-devkit-v1"]["build_src_filter"]
    print(f"Native binding flag ownership: {owners}")

    elf = BUILD / "firmware.elf"
    rf_object = BUILD / "src/classification/RandomForestClassifier.cpp.o"
    rule_object = BUILD / "src/classification/RuleBaselineClassifier.cpp.o"
    assert all(path.is_file() for path in (elf, rf_object, rule_object))
    excluded = ("NativeRfBinding", "NativeRfPrediction", "syntheticRfConstPrediction",
                "syntheticFixtureTree", "syntheticRfFeaturePrediction", "SYNTHETIC_RF_TEST_V1",
                "SYNTHETIC_RULE_TEST_V1")
    for path in (elf, rf_object, rule_object):
        result = invoke([nm, "-C", path])
        assert not any(token in result.stdout or token.encode() in path.read_bytes() for token in excluded), path
        if path == rf_object:
            assert "RandomForestClassifier::isReady() const" in result.stdout
            assert "RandomForestClassifier::classify(" in result.stdout
        print(f"PASS: inspected {path.name}; no native backend or fixture evidence present")

def main():
    cli = argparse.ArgumentParser()
    cli.add_argument("--nm", required=True, help="Installed Xtensa nm for the freshly built ESP32 artifacts")
    args = cli.parse_args()
    audit_build(args.nm)
    with TemporaryDirectory(prefix="orange-stage8a-isolation-") as directory:
        work = Path(directory)
        result = run_probe(work)
        print(result.stdout, end="")
        assert result.returncode == 0
        for marker in ("ARDUINO", "ESP_PLATFORM"):
            negative = invoke([CXX, *RELEASE_FLAGS, f"-D{marker}=1", f"-D{FLAG}=1", "-fsyntax-only",
                               CLASSIFICATION / "RandomForestClassifier.cpp"], check=False)
            assert negative.returncode != 0 and "synthetic classifier binding is native-only" in negative.stderr
            print(f"PASS: forcing native binding with {marker} rejected at compile time")
        native_test = PROJECT / "test/native/test_classification"
        accidental_fixture = work / "accidental_fixture.cpp"
        accidental_fixture.write_text('#include "RfChecks.hpp"\n')
        negative = invoke([CXX, *RELEASE_FLAGS, f"-I{native_test}", "-fsyntax-only", accidental_fixture], check=False)
        assert negative.returncode != 0 and "RF fixture must never be compiled for production" in negative.stderr
        print("PASS: including the fixture header without native binding rejected at compile time")

if __name__ == "__main__":
    main()
