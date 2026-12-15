#pragma once

#include <unity.h>

#include "application/ClassificationAdmission.hpp"
#include "classification/RandomForestClassifier.hpp"
#include "classification/RuleBaselineClassifier.hpp"
#include "config/HardwareConfig.hpp"

namespace stage8_test {
using namespace orange_sorter;
using namespace orange_sorter::application;
using namespace orange_sorter::classification;
using namespace orange_sorter::models;

constexpr char kRuleVersion[] = "SYNTHETIC_RULE_TEST_V1";
constexpr char kRfVersion[] = "SYNTHETIC_RF_TEST_V1";
constexpr uint32_t kProfileId = 17;
constexpr uint32_t kSchema = 8;
constexpr SizeBands kBands{30, 60, 70, 90};

constexpr ClassifierCalibration kCalibration{
    {kProfileId, CalibrationOrigin::Synthetic},
    {{0, 0, 0, 0, true, 0}, config::HardwareConfig::kTcs34725NominalAtime,
     config::HardwareConfig::kTcs34725NominalGainX},
    {{1000, 1000, 1000, 1000, true, 0}, config::HardwareConfig::kTcs34725NominalAtime,
     config::HardwareConfig::kTcs34725NominalGainX},
    // Synthetic alpha 0 makes the EC-01 answer d0 - distance, independently of firmware.
    {165, 0, 65, 155},
};

constexpr RuleBaselineConfig kRules{
    kCalibration, kBands,
    {{{MaturityCategory::Mentah, {{{0, 0.25f}, {0, 1}, {0, 1}}}},
      {MaturityCategory::SetengahMatang, {{{0.25f, 0.5f}, {0, 1}, {0, 1}}}},
      {MaturityCategory::Matang, {{{0.75f, 1}, {0, 1}, {0, 1}}}}}},
    kRuleVersion,
};

inline FruitMeasurement measure(uint16_t red = 125, float diameter = 65) {
    return {9, {red, 400, 200, 800, true, 110}, {165 - diameter, diameter, true, 120},
            true, kCalibration.provenance};
}

inline AcquisitionResult acquire(FruitMeasurement measurement = measure()) {
    return {measurement,
            {measurement.color.red / 1000.0f, 0.4f, 0.2f, 0.8f, true, measurement.color.capturedAtMs},
            AcquisitionError::Ok, hardware::ColorSensorError::Ok, hardware::ColorSensorError::Ok,
            hardware::SizeSensorError::Ok, 100, 130};
}

inline ClassificationResult dirty() {
    return {MaturityCategory::Matang, SizeCategory::Besar, TargetBin::W3_Matang,
            BusinessGrade::Premium, true, "OLD"};
}

inline void assertCleared(const ClassificationResult& out) {
    TEST_ASSERT_FALSE(out.valid);
    TEST_ASSERT_EQUAL_INT(-1, static_cast<int>(out.maturity));
    TEST_ASSERT_EQUAL_INT(-1, static_cast<int>(out.size));
    TEST_ASSERT_EQUAL_INT(-1, static_cast<int>(out.targetBin));
    TEST_ASSERT_EQUAL_INT(-1, static_cast<int>(out.businessGrade));
    TEST_ASSERT_EQUAL_STRING("UNINITIALIZED", out.modelVersion);
}

inline void assertLabels(const ClassificationResult& out, MaturityCategory maturity,
                         SizeCategory size, const char* version = kRuleVersion) {
    TEST_ASSERT_TRUE(out.valid);
    TEST_ASSERT_TRUE(out.maturity == maturity);
    TEST_ASSERT_TRUE(out.size == size);
    TEST_ASSERT_TRUE(out.targetBin == TargetBin::None);
    TEST_ASSERT_TRUE(out.businessGrade == BusinessGrade::Unknown);
    TEST_ASSERT_EQUAL_STRING(version, out.modelVersion);
}

inline NativeRfPrediction fixturePrediction = {ClassifierError::Ok, 2};
inline unsigned rfCalls = 0;
inline NativeRfPrediction syntheticRfConstPrediction(const FruitMeasurement&) {
    ++rfCalls;
    return fixturePrediction;
}
inline constexpr NativeRfBinding kRfBinding{syntheticRfConstPrediction, kCalibration.provenance, kSchema, kRfVersion};
}
