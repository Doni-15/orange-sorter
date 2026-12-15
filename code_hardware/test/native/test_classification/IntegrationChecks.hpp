#pragma once

#include <cstdio>
#include <cstring>
#include <limits>

namespace stage8_test {

struct AcquisitionFixture {
    uint32_t ms = 100;
    bool colorFailed = false;
    FruitMeasurement input = measure();

    AcquisitionInputs bind() {
        return {
            this,
            [](void* ctx, uint8_t count, ColorReading& out) {
                auto& fixture = *static_cast<AcquisitionFixture*>(ctx);
                TEST_ASSERT_EQUAL_UINT(10, count);
                if (fixture.colorFailed) {
                    return hardware::ColorSensorError::ReadFailed;
                }
                out = fixture.input.color;
                out.capturedAtMs = fixture.ms += 10;
                return hardware::ColorSensorError::Ok;
            },
            [](void* ctx, const calibration::SizeCalibration& profile, SizeReading& out) {
                auto& fixture = *static_cast<AcquisitionFixture*>(ctx);
                TEST_ASSERT_EQUAL_FLOAT(165, profile.d0Mm);
                out = fixture.input.size;
                out.capturedAtMs = fixture.ms += 10;
                return hardware::SizeSensorError::Ok;
            },
            [](void* ctx) { return static_cast<AcquisitionFixture*>(ctx)->ms; }
        };
    }
};

void test_stage6_stage8_integration_preserves_attempt_and_recovers() {
    AcquisitionFixture fixture;
    const MeasurementProvenance key = kCalibration.provenance;
    const AcquisitionProfile profile{key.profileId, key.origin, kCalibration.black,
                                     kCalibration.white, kCalibration.chamber};
    MeasurementAcquisition acquisition(fixture.bind(), UINT32_MAX);
    const RuleBaselineClassifier rule(kRules);
    auto out = dirty();
    const auto first = acquisition.acquire(profile);
    TEST_ASSERT_TRUE(first.error == AcquisitionError::Ok);
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, first.measurement.sequenceId);
    TEST_ASSERT_TRUE(classifyCurrentAttempt(first, UINT32_MAX, fixture.ms, 20, rule, out) == ClassifierError::Ok);
    assertLabels(out, MaturityCategory::Mentah, SizeCategory::Sedang);

    fixture.colorFailed = true;
    const auto failed = acquisition.acquire(profile);
    TEST_ASSERT_EQUAL_UINT32(1, failed.measurement.sequenceId);
    TEST_ASSERT_TRUE(classifyCurrentAttempt(first, 1, fixture.ms, 20, rule, out) == ClassifierError::InvalidInput);
    assertCleared(out);
    TEST_ASSERT_TRUE(classifyCurrentAttempt(failed, 1, fixture.ms, 20, rule, out) == ClassifierError::InvalidInput);
    assertCleared(out);

    fixture.colorFailed = false;
    fixture.input = measure(900, 50);
    const auto recovered = acquisition.acquire(profile);
    TEST_ASSERT_EQUAL_UINT32(2, recovered.measurement.sequenceId);
    TEST_ASSERT_TRUE(classifyCurrentAttempt(recovered, 2, fixture.ms, 20, rule, out) == ClassifierError::Ok);
    assertLabels(out, MaturityCategory::Matang, SizeCategory::Kecil);
}

void test_seeded_numeric_and_recovery_scenarios_against_partition_oracle() {
    const RuleBaselineClassifier rule(kRules);
    const RandomForestClassifier rf(kCalibration, kBands, kRfBinding, kSchema, kRfVersion);
    uint32_t seed = 0xEC010008u;
    const auto draw = [&seed]() {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return seed;
    };
    auto out = dirty();
    unsigned okRule = 0;
    unsigned okRf = 0;
    constexpr unsigned kCases = 12000;
    for (unsigned index = 0; index < kCases; ++index) {
        const auto red = draw() % 1101;
        const auto sizeEighths = draw() % 801 + 80;
        const float diameterMm = sizeEighths / 8.0f;
        const unsigned mode = index % 15;
        const uint32_t age = mode == 12 ? 26 : 25;
        auto sample = measure(red, diameterMm);
        sample.color.green = draw() % 1001;
        sample.color.blue = draw() % 1001;
        sample.color.clear = draw() % 1001;
        auto capture = acquire(sample);
        capture.calibratedColor.green = sample.color.green / 1000.0f;
        capture.calibratedColor.blue = sample.color.blue / 1000.0f;
        capture.calibratedColor.clear = sample.color.clear / 1000.0f;
        uint32_t latestId = 9;
        switch (mode) {
            case 1: capture.measurement.complete = false; break;
            case 2: capture.measurement.color.valid = false; break;
            case 3: capture.measurement.provenance.profileId ^= 0x80000000u; break;
            case 4: capture.measurement.provenance.origin = CalibrationOrigin::Physical; break;
            case 5: capture.measurement.size.estimatedDiameterMm = std::numeric_limits<float>::infinity(); break;
            case 6: capture.measurement.size.rawDistanceMm = std::numeric_limits<float>::quiet_NaN(); break;
            case 7: capture.measurement.size.estimatedDiameterMm = -diameterMm; break;
            case 8: capture.measurement.size.rawDistanceMm = std::numeric_limits<float>::max(); break;
            case 9: capture.measurement.color.red = UINT16_MAX; break;
            case 10: capture.measurement.size.estimatedDiameterMm += 1; break;
            case 11: latestId = 10; break;
            case 13: capture.measurement.provenance.profileId++; latestId = 10; break;
            default: break;
        }
        const auto maturity = red < 250 ? MaturityCategory::Mentah : red < 500 ? MaturityCategory::SetengahMatang :
                              red < 750 ? MaturityCategory::Unknown : MaturityCategory::Matang;
        const auto size = sizeEighths < 480 ? SizeCategory::Kecil :
                          sizeEighths <= 560 ? SizeCategory::Sedang : SizeCategory::Besar;
        const bool inputValid = (mode == 0 || mode == 14) && red <= 1000 && sizeEighths <= 800;
        const bool sizeInBand = sizeEighths >= 240 && sizeEighths <= 720;
        char context[140];
        std::snprintf(context, sizeof context, "seed=0xEC010008 case=%u mode=%u R=%u size_eighths=%u",
                      index, mode, red, sizeEighths);

        const auto expectedRule = !inputValid ? ClassifierError::InvalidInput :
                                  (!sizeInBand || maturity == MaturityCategory::Unknown) ?
                                      ClassifierError::OutOfDomain : ClassifierError::Ok;
        TEST_ASSERT_TRUE_MESSAGE(classifyCurrentAttempt(capture, latestId, 110 + age, 25, rule, out) ==
                                 expectedRule, context);
        if (expectedRule == ClassifierError::Ok) {
            assertLabels(out, maturity, size);
            ++okRule;
        } else {
            assertCleared(out);
        }
        fixturePrediction = {ClassifierError::Ok, index % 3};
        const auto expectedRf = !inputValid ? ClassifierError::InvalidInput :
                                !sizeInBand ? ClassifierError::OutOfDomain : ClassifierError::Ok;
        TEST_ASSERT_TRUE_MESSAGE(classifyCurrentAttempt(capture, latestId, 110 + age, 25, rf, out) ==
                                 expectedRf, context);
        if (expectedRf == ClassifierError::Ok) {
            constexpr MaturityCategory classes[]{MaturityCategory::Mentah, MaturityCategory::SetengahMatang,
                                                MaturityCategory::Matang};
            assertLabels(out, classes[index % 3], size, kRfVersion);
            ++okRf;
        } else {
            assertCleared(out);
        }
    }
    TEST_ASSERT_TRUE(okRule > 0 && okRf > 0);
    TEST_ASSERT_EQUAL_UINT(okRf, rfCalls);
    std::printf("CLASSIFICATION_ORACLE seed=0xEC010008 cases=%u checks=%u rule_ok=%u rf_ok=%u\n",
                kCases, kCases * 2, okRule, okRf);
}
}
