#pragma once

#include <cmath>
#include <limits>

namespace stage8_test {

class SpyClassifier final : public IClassifier {
public:
    mutable unsigned calls = 0;
    ClassifierError status = ClassifierError::Ok;
    bool ready = true;
    ClassificationResult response{MaturityCategory::Mentah, SizeCategory::Sedang, TargetBin::None,
                                  BusinessGrade::Unknown, true, kRuleVersion};

    bool isReady() const override { return ready && status != ClassifierError::ModelNotReady; }
    const char* modelVersion() const override { return kRuleVersion; }
    ClassifierError classify(const FruitMeasurement&, ClassificationResult& outResult) const override {
        ++calls;
        outResult = response;
        return status;
    }
};

void test_attempt_rejects_faults_identity_and_inconsistent_metadata() {
    using ColorError = hardware::ColorSensorError;
    using SizeError = hardware::SizeSensorError;
    SpyClassifier classifier;
    const auto reject = [&](const AcquisitionResult& attempt, uint32_t sequence = 9) {
        auto out = dirty();
        TEST_ASSERT_TRUE(classifyCurrentAttempt(attempt, sequence, 135, 30, classifier, out) ==
                         ClassifierError::InvalidInput);
        assertCleared(out);
        TEST_ASSERT_EQUAL_UINT(0, classifier.calls);
    };
    for (unsigned bits = 0; bits < 16; ++bits) {
        if (bits == 15) {
            continue;
        }
        auto attempt = acquire();
        attempt.error = (bits & 1) ? AcquisitionError::Ok : AcquisitionError::InvalidSize;
        attempt.measurement.complete = (bits & 2) != 0;
        attempt.measurement.color.valid = (bits & 4) != 0;
        attempt.measurement.size.valid = (bits & 8) != 0;
        reject(attempt);
    }
    reject(acquire(), 8);
    reject(acquire(), 0);
    auto attempt = acquire();
    attempt.measurement.sequenceId = 0;
    reject(attempt, 0);
    attempt = acquire();
    attempt.startedAtMs.reset();
    reject(attempt);
    attempt = acquire();
    attempt.finishedAtMs.reset();
    reject(attempt);
    attempt = acquire();
    attempt.colorStatus.reset();
    reject(attempt);
    attempt = acquire();
    attempt.colorStatus = ColorError::ReadFailed;
    reject(attempt);
    attempt = acquire();
    attempt.sizeStatus = SizeError::EchoTimeout;
    reject(attempt);
    attempt = acquire();
    attempt.calibrationStatus = ColorError::InvalidCalibration;
    reject(attempt);
    attempt = acquire();
    attempt.calibratedColor.valid = false;
    reject(attempt);
    attempt = acquire();
    ++attempt.calibratedColor.capturedAtMs;
    reject(attempt);
    for (float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                      -0.1f, 1.1f}) {
        attempt = acquire();
        attempt.calibratedColor.clear = bad;
        reject(attempt);
    }
    attempt = acquire();
    attempt.finishedAtMs = 119;
    reject(attempt);
    attempt = acquire();
    attempt.finishedAtMs = 136;
    reject(attempt);
    attempt = acquire();
    attempt.measurement.color.capturedAtMs = 99;
    attempt.calibratedColor.capturedAtMs = 99;
    reject(attempt);
    attempt = acquire();
    attempt.measurement.color.capturedAtMs = 121;
    attempt.calibratedColor.capturedAtMs = 121;
    reject(attempt);
}

void test_freshness_uses_oldest_capture_and_wraps_on_same_epoch() {
    const RuleBaselineClassifier rule(kRules);
    for (const uint64_t epoch : {100ull, static_cast<unsigned long long>(UINT32_MAX) - 15}) {
        auto attempt = acquire();
        attempt.startedAtMs = static_cast<uint32_t>(epoch);
        attempt.finishedAtMs = static_cast<uint32_t>(epoch + 30);
        attempt.calibratedColor.capturedAtMs = static_cast<uint32_t>(epoch + 10);
        attempt.measurement.color.capturedAtMs = static_cast<uint32_t>(epoch + 10);
        attempt.measurement.size.capturedAtMs = static_cast<uint32_t>(epoch + 20);
        for (const uint64_t offset : {29ull, 30ull, 34ull, 35ull, 36ull, 0x80000000ull}) {
            const auto now = static_cast<uint32_t>(epoch + offset);
            auto out = dirty();
            const auto status = classifyCurrentAttempt(attempt, 9, now, 25, rule, out);
            if (offset >= 30 && offset <= 35) {
                TEST_ASSERT_TRUE(status == ClassifierError::Ok);
                assertLabels(out, MaturityCategory::Mentah, SizeCategory::Sedang);
            } else {
                TEST_ASSERT_TRUE(status == ClassifierError::InvalidInput);
                assertCleared(out);
            }
        }
        for (const uint32_t agePolicy : {0u, 0x80000000u}) {
            auto out = dirty();
            TEST_ASSERT_TRUE(classifyCurrentAttempt(attempt, 9, *attempt.finishedAtMs,
                                                     agePolicy, rule, out) == ClassifierError::InvalidInput);
            assertCleared(out);
        }
        // The captures may coincide in the same millisecond.
        attempt.measurement.size.capturedAtMs = attempt.measurement.color.capturedAtMs;
        ClassificationResult out;
        TEST_ASSERT_TRUE(classifyCurrentAttempt(attempt, 9, *attempt.finishedAtMs, 25, rule, out) ==
                         ClassifierError::Ok);
    }
}

void test_classification_admission_rejects_unauthorized_output_and_recovers() {
    SpyClassifier classifier;
    const auto valid = classifier.response;
    auto out = dirty();
    const auto attempt = acquire();
    const auto run = [&] { return classifyCurrentAttempt(attempt, 9, 130, 25, classifier, out); };
    TEST_ASSERT_TRUE(run() == ClassifierError::Ok);
    for (const auto invalid : {dirty(),
                               ClassificationResult{MaturityCategory::Mentah, SizeCategory::Kecil, TargetBin::None,
                                                    BusinessGrade::Premium, true, kRuleVersion},
                               ClassificationResult{static_cast<MaturityCategory>(7), SizeCategory::Kecil,
                                                    TargetBin::None, BusinessGrade::Unknown, true, kRuleVersion},
                               ClassificationResult{MaturityCategory::Mentah, static_cast<SizeCategory>(7),
                                                    TargetBin::None, BusinessGrade::Unknown, true, kRuleVersion},
                               ClassificationResult{MaturityCategory::Mentah, SizeCategory::Kecil, TargetBin::None,
                                                    BusinessGrade::Unknown, true, nullptr},
                               ClassificationResult{MaturityCategory::Mentah, SizeCategory::Kecil, TargetBin::None,
                                                    BusinessGrade::Unknown, true, ""},
                               ClassificationResult{}}) {
        classifier.response = invalid;
        out = dirty();
        TEST_ASSERT_TRUE(run() == ClassifierError::InvalidInput);
        assertCleared(out);
    }
    classifier.response = valid;
    classifier.ready = false;
    const auto callsBefore = classifier.calls;
    TEST_ASSERT_TRUE(run() == ClassifierError::ModelNotReady);
    assertCleared(out);
    TEST_ASSERT_EQUAL_UINT(callsBefore, classifier.calls);
    classifier.ready = true;
    for (auto* wrongVersion : {"UNINITIALIZED", "SYNTHETIC_WRONG"}) {
        classifier.response.modelVersion = wrongVersion;
        TEST_ASSERT_TRUE(run() == ClassifierError::InvalidInput);
        assertCleared(out);
    }
    for (auto error : {ClassifierError::InvalidInput, ClassifierError::OutOfDomain, ClassifierError::ModelNotReady}) {
        classifier.status = error;
        classifier.response = dirty();
        out = dirty();
        TEST_ASSERT_TRUE(run() == error);
        assertCleared(out);
    }
    classifier.status = ClassifierError::Ok;
    classifier.response = valid;
    TEST_ASSERT_TRUE(run() == ClassifierError::Ok);
    assertLabels(out, MaturityCategory::Mentah, SizeCategory::Sedang);
}

void test_both_classifiers_reject_incomplete_provenance_and_numeric_faults() {
    const RuleBaselineClassifier rule(kRules);
    const RandomForestClassifier rf(kCalibration, kBands, kRfBinding, kSchema, kRfVersion);
    const IClassifier* classifiers[]{&rule, &rf};
    const auto reject = [&](const FruitMeasurement& measurement) {
        for (const auto* classifier : classifiers) {
            auto out = dirty();
            TEST_ASSERT_TRUE(classifier->classify(measurement, out) == ClassifierError::InvalidInput);
            assertCleared(out);
        }
        TEST_ASSERT_EQUAL_UINT(0, rfCalls);
    };
    for (unsigned bits = 0; bits < 7; ++bits) {
        auto measurement = measure();
        measurement.complete = (bits & 1) != 0;
        measurement.color.valid = (bits & 2) != 0;
        measurement.size.valid = (bits & 4) != 0;
        reject(measurement);
    }
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    const auto inf = std::numeric_limits<float>::infinity();
    for (float value : {nan, inf, -inf, -0.0f, 0.0f, -65.0f, std::numeric_limits<float>::max(),
                        std::numeric_limits<float>::denorm_min()}) {
        auto measurement = measure();
        measurement.size.estimatedDiameterMm = value;
        reject(measurement);
        measurement = measure();
        measurement.size.rawDistanceMm = value;
        reject(measurement);
    }
    for (const auto origin : {CalibrationOrigin::Unspecified, CalibrationOrigin::Physical,
                              CalibrationOrigin::Provisional, static_cast<CalibrationOrigin>(255)}) {
        auto measurement = measure();
        measurement.provenance.origin = origin;
        reject(measurement);
    }
    for (auto id : {0u, kProfileId + 1}) {
        auto measurement = measure();
        measurement.provenance.profileId = id;
        reject(measurement);
    }
    auto measurement = measure();
    ++measurement.size.estimatedDiameterMm;
    reject(measurement);
    measurement = measure();
    measurement.sequenceId = 0;
    reject(measurement);
    measurement = measure();
    measurement.size.capturedAtMs = measurement.color.capturedAtMs - 1;
    reject(measurement);
    measurement.size.capturedAtMs = measurement.color.capturedAtMs + 0x80000000u;
    reject(measurement);

    // ATIME 0xEB is the accepted nominal profile used by this fixture.
    static_assert(config::HardwareConfig::kTcs34725NominalAtime == 0xEB);
    constexpr uint16_t kClip = (256 - 0xEB) * 1024;
    for (uint16_t count : {kClip, uint16_t(kClip + 1), uint16_t(UINT16_MAX)}) {
        for (auto channel : {&ColorReading::red, &ColorReading::green, &ColorReading::blue, &ColorReading::clear}) {
            auto sample = measure();
            sample.color.*channel = count;
            reject(sample);
        }
    }
}

void test_calibration_readiness_and_optical_domains() {
    auto profile = kCalibration;
    const auto reject = [&] {
        auto settings = kRules;
        settings.calibration = profile;
        const RuleBaselineClassifier rule(settings);
        const RandomForestClassifier rf(profile, kBands, kRfBinding, kSchema, kRfVersion);
        for (const IClassifier* classifier : {static_cast<const IClassifier*>(&rule),
                                              static_cast<const IClassifier*>(&rf)}) {
            auto out = dirty();
            TEST_ASSERT_FALSE(classifier->isReady());
            TEST_ASSERT_EQUAL_STRING("UNINITIALIZED", classifier->modelVersion());
            TEST_ASSERT_TRUE(classifier->classify(measure(), out) == ClassifierError::ModelNotReady);
            assertCleared(out);
        }
    };
    profile.white.reading.clear = profile.black.reading.clear;
    reject();
    profile = kCalibration;
    profile.black.reading.red = profile.white.reading.red + 1;
    reject();
    profile = kCalibration;
    profile.white.reading.valid = false;
    reject();
    profile = kCalibration;
    ++profile.white.gainX;
    reject();
    profile = kCalibration;
    ++profile.black.atime;
    reject();
    profile = kCalibration;
    profile.chamber.d0Mm = std::numeric_limits<float>::infinity();
    reject();
    profile = kCalibration;
    profile.provenance.profileId = 0;
    reject();
    profile = kCalibration;
    profile.provenance.origin = CalibrationOrigin::Physical;
    reject();

    auto config = kRules;
    config.calibration.white.reading.red = 21503;
    const RuleBaselineClassifier bright(config);
    auto out = dirty();
    TEST_ASSERT_TRUE(bright.isReady());
    TEST_ASSERT_TRUE(bright.classify(measure(21503), out) == ClassifierError::Ok);
    assertLabels(out, MaturityCategory::Matang, SizeCategory::Sedang);

    auto sample = measure(125);
    sample.color.clear = 0;
    const RuleBaselineClassifier rule(kRules);
    TEST_ASSERT_TRUE(rule.classify(sample, out) == ClassifierError::Ok);
    assertLabels(out, MaturityCategory::Mentah, SizeCategory::Sedang);
    config = kRules;
    config.calibration.black.reading.clear = 1;
    const RuleBaselineClassifier lowClear(config);
    TEST_ASSERT_TRUE(lowClear.classify(sample, out) == ClassifierError::InvalidInput);
    assertCleared(out);
    sample.color.clear = 1001;
    TEST_ASSERT_TRUE(rule.classify(sample, out) == ClassifierError::InvalidInput);
    assertCleared(out);
}
void test_ready_size_domain_must_fit_ec01_profile() {
    auto config = kRules;
    for (const auto bands : {SizeBands{200, 210, 220, 230}, SizeBands{1, 10, 20, 40},
                             SizeBands{30, 60, 70, 101}}) {
        config.size = bands;
        const RuleBaselineClassifier rule(config);
        const RandomForestClassifier rf(kCalibration, bands, kRfBinding, kSchema, kRfVersion);
        TEST_ASSERT_FALSE(rule.isReady());
        TEST_ASSERT_FALSE(rf.isReady());
    }
    config.size = {10, 60, 70, 100};
    const RuleBaselineClassifier rule(config);
    const RandomForestClassifier rf(kCalibration, config.size, kRfBinding, kSchema, kRfVersion);
    TEST_ASSERT_TRUE(rule.isReady());
    TEST_ASSERT_TRUE(rf.isReady());
}

}
