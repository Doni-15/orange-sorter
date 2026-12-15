#pragma once

#if !defined(ORANGE_SORTER_NATIVE_CLASSIFICATION_TEST) || defined(ARDUINO) || defined(ESP_PLATFORM)
#error "Stage 8A RF fixture must never be compiled for production"
#endif

#include <array>
#include <cmath>
#include <limits>

namespace stage8_test {

void test_rf_binding_requires_ready_metadata_and_compatible_profile() {
    const auto reject = [](NativeRfBinding binding, uint32_t schema, const char* version) {
        const RandomForestClassifier model(kCalibration, kBands, binding, schema, version);
        auto out = dirty();
        TEST_ASSERT_FALSE(model.isReady());
        TEST_ASSERT_EQUAL_STRING("UNINITIALIZED", model.modelVersion());
        TEST_ASSERT_TRUE(model.classify(measure(), out) == ClassifierError::ModelNotReady);
        assertCleared(out);
        TEST_ASSERT_EQUAL_UINT(0, rfCalls);
    };
    reject({}, kSchema, kRfVersion);
    reject(kRfBinding, 0, kRfVersion);
    reject(kRfBinding, kSchema + 1, kRfVersion);
    reject(kRfBinding, kSchema, "SYNTHETIC_RF_WRONG");
    reject(kRfBinding, kSchema, nullptr);
    auto binding = kRfBinding;
    binding.provenance.profileId++;
    reject(binding, kSchema, kRfVersion);
    binding = kRfBinding;
    binding.provenance.origin = CalibrationOrigin::Provisional;
    reject(binding, kSchema, kRfVersion);
    for (const char* version : {static_cast<const char*>(nullptr), "", "SYNTHETIC_", "RF_UNCONFIRMED"}) {
        binding = kRfBinding;
        binding.version = version;
        reject(binding, kSchema, version);
    }
    binding = kRfBinding;
    const RandomForestClassifier immutable(kCalibration, kBands, binding, kSchema, kRfVersion);
    binding.version = "SYNTHETIC_RF_ALTERED";
    binding.predict = nullptr;
    TEST_ASSERT_TRUE(immutable.isReady());
    TEST_ASSERT_EQUAL_STRING(kRfVersion, immutable.modelVersion());
}

void test_rf_original_integer_domain_and_reused_output() {
    const RandomForestClassifier rf(kCalibration, kBands, kRfBinding, kSchema, kRfVersion);
    auto out = dirty();
    constexpr int64_t outputs[] = {-1, 0, 1, 2, 3, 127, 128, 255, 256, 257, 258, -128, -129, -255,
                                    -256, INT32_MIN, INT32_MAX, INT64_MIN, INT64_MAX, 4294967296LL};
    constexpr MaturityCategory labels[] = {MaturityCategory::Mentah, MaturityCategory::SetengahMatang,
                                          MaturityCategory::Matang};
    for (const auto classId : outputs) {
        fixturePrediction = {ClassifierError::Ok, classId};
        out = dirty();
        const auto status = rf.classify(measure(), out);
        if (0 <= classId && classId <= 2) {
            TEST_ASSERT_TRUE(status == ClassifierError::Ok);
            assertLabels(out, labels[classId], SizeCategory::Sedang, kRfVersion);
        } else {
            TEST_ASSERT_TRUE(status == ClassifierError::OutOfDomain);
            assertCleared(out);
        }
    }
    fixturePrediction = {ClassifierError::Ok, 2};
    TEST_ASSERT_TRUE(rf.classify(measure(), out) == ClassifierError::Ok);
    fixturePrediction = {ClassifierError::OutOfDomain, 0};
    TEST_ASSERT_TRUE(rf.classify(measure(), out) == ClassifierError::OutOfDomain);
    assertCleared(out);
    fixturePrediction = {static_cast<ClassifierError>(255), 0};
    TEST_ASSERT_TRUE(rf.classify(measure(), out) == ClassifierError::OutOfDomain);
    assertCleared(out);
    fixturePrediction = {ClassifierError::Ok, 0};
    TEST_ASSERT_TRUE(rf.classify(measure(), out) == ClassifierError::Ok);
    assertLabels(out, MaturityCategory::Mentah, SizeCategory::Sedang, kRfVersion);
    TEST_ASSERT_EQUAL_UINT(sizeof(outputs) / sizeof(outputs[0]) + 4, rfCalls);
}

// This deliberately artificial schema exists only to prove adapter behavior.
constexpr std::size_t kSyntheticFeatureCount = 3;
inline std::array<float, kSyntheticFeatureCount> recordedFeatures{};
inline unsigned featureCalls = 0;
inline unsigned treeCalls = 0;

inline NativeRfPrediction syntheticFixtureTree(const float* features, std::size_t count) {
    ++treeCalls;
    if (count != kSyntheticFeatureCount || !(features[1] >= 3.0f && features[1] <= 9.0f)) {
        return {ClassifierError::OutOfDomain, -1};
    }
    if (features[0] <= 0.25f) {
        return {ClassifierError::Ok, 0};
    }
    return {ClassifierError::Ok, features[2] >= 0.5f ? 2 : 1};
}

inline NativeRfPrediction syntheticRfFeaturePrediction(const FruitMeasurement& observation) {
    ++featureCalls;
    if (observation.color.clear == 0) {
        return {ClassifierError::OutOfDomain, -1};
    }
    recordedFeatures = {
        observation.color.red / static_cast<float>(observation.color.clear),
        observation.size.estimatedDiameterMm / 10.0f,
        std::round(observation.color.blue / 250.0f) * 0.25f,
    };
    return syntheticFixtureTree(recordedFeatures.data(), recordedFeatures.size());
}

void test_synthetic_adapter_feature_order_units_rounding_and_split() {
    featureCalls = treeCalls = 0;
    const NativeRfBinding binding{syntheticRfFeaturePrediction, kCalibration.provenance, kSchema, kRfVersion};
    const RandomForestClassifier rf(kCalibration, kBands, binding, kSchema, kRfVersion);
    ClassificationResult out;
    for (const auto red : {199u, 200u, 201u}) {
        for (const auto blue : {124u, 125u, 374u, 375u}) {
            auto sample = measure(red, 75);
            sample.color.blue = blue;
            TEST_ASSERT_TRUE(rf.classify(sample, out) == ClassifierError::Ok);
            const auto expected = red <= 200 ? MaturityCategory::Mentah :
                                  blue >= 375 ? MaturityCategory::Matang : MaturityCategory::SetengahMatang;
            assertLabels(out, expected, SizeCategory::Besar, kRfVersion);
            const double expectedRatio = double(red) / 800.0;
            const double expectedBucket = blue < 125 ? 0.0 : blue < 375 ? 0.25 : 0.5;
            TEST_ASSERT_FLOAT_WITHIN(0.0000001f, static_cast<float>(expectedRatio), recordedFeatures[0]);
            TEST_ASSERT_EQUAL_FLOAT(7.5f, recordedFeatures[1]);
            TEST_ASSERT_EQUAL_FLOAT(static_cast<float>(expectedBucket), recordedFeatures[2]);
        }
    }
    auto zero = measure();
    zero.color.clear = 0;
    TEST_ASSERT_TRUE(rf.classify(zero, out) == ClassifierError::OutOfDomain);
    assertCleared(out);
    TEST_ASSERT_EQUAL_UINT(13, featureCalls);
    TEST_ASSERT_EQUAL_UINT(12, treeCalls);
    // Direct split diagnostics use adjacent representable floats in the fixture's domain.
    for (auto ratio : {std::nextafter(0.25f, 0.0f), 0.25f, std::nextafter(0.25f, 1.0f)}) {
        const float vector[]{ratio, 6.5, 0.5};
        TEST_ASSERT_EQUAL_INT64(ratio > 0.25f ? 2 : 0, syntheticFixtureTree(vector, 3).classId);
        TEST_ASSERT_TRUE(syntheticFixtureTree(vector, 2).status == ClassifierError::OutOfDomain);
    }
}

void test_both_classifiers_preserve_measurement_and_separate_size() {
    const RuleBaselineClassifier rule(kRules);
    const RandomForestClassifier rf(kCalibration, kBands, kRfBinding, kSchema, kRfVersion);
    const IClassifier* classifiers[]{&rule, &rf};
    constexpr MaturityCategory labels[]{MaturityCategory::Mentah, MaturityCategory::SetengahMatang,
                                        MaturityCategory::Matang};
    constexpr SizeCategory sizes[]{SizeCategory::Kecil, SizeCategory::Sedang, SizeCategory::Besar};
    constexpr uint16_t reds[]{125, 250, 875};
    constexpr float mm[]{50, 65, 85};
    auto out = dirty();
    for (unsigned c = 0; c < 3; ++c) {
        fixturePrediction = {ClassifierError::Ok, c};
        for (unsigned size = 0; size < 3; ++size) {
            auto reading = measure(reds[c], mm[size]);
            const auto original = reading;
            for (const auto* classifier : classifiers) {
                TEST_ASSERT_TRUE(classifier->classify(reading, out) == ClassifierError::Ok);
                assertLabels(out, labels[c], sizes[size], classifier->modelVersion());
                TEST_ASSERT_EQUAL_UINT32(original.sequenceId, reading.sequenceId);
                TEST_ASSERT_EQUAL(original.complete, reading.complete);
                TEST_ASSERT_EQUAL_UINT32(original.provenance.profileId, reading.provenance.profileId);
                TEST_ASSERT_TRUE(original.provenance.origin == reading.provenance.origin);
                for (auto channel : {&ColorReading::red, &ColorReading::green, &ColorReading::blue, &ColorReading::clear}) {
                    TEST_ASSERT_EQUAL_UINT16(original.color.*channel, reading.color.*channel);
                }
                TEST_ASSERT_EQUAL_UINT32(original.color.capturedAtMs, reading.color.capturedAtMs);
                TEST_ASSERT_EQUAL_UINT32(original.size.capturedAtMs, reading.size.capturedAtMs);
                TEST_ASSERT_EQUAL(original.color.valid, reading.color.valid);
                TEST_ASSERT_EQUAL(original.size.valid, reading.size.valid);
                TEST_ASSERT_EQUAL_FLOAT(original.size.rawDistanceMm, reading.size.rawDistanceMm);
                TEST_ASSERT_EQUAL_FLOAT(original.size.estimatedDiameterMm, reading.size.estimatedDiameterMm);
            }
        }
    }
}
}
