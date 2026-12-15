#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace stage8_test {

void test_exhaustive_small_domain_and_repeatable_independent_labels() {
    const RuleBaselineClassifier rule(kRules);
    auto permuted = kRules;
    std::reverse(permuted.rules.begin(), permuted.rules.end());
    const RuleBaselineClassifier reordered(permuted);
    const struct { uint16_t red; MaturityCategory maturity; } colors[] = {
        {0, MaturityCategory::Mentah}, {249, MaturityCategory::Mentah},
        {250, MaturityCategory::SetengahMatang}, {499, MaturityCategory::SetengahMatang},
        {500, MaturityCategory::Unknown}, {749, MaturityCategory::Unknown},
        {750, MaturityCategory::Matang}, {1000, MaturityCategory::Matang},
    };
    const struct { float mm; SizeCategory size; } sizes[] = {
        {29, SizeCategory::Unknown}, {30, SizeCategory::Kecil}, {50, SizeCategory::Kecil},
        {59, SizeCategory::Kecil}, {60, SizeCategory::Sedang}, {70, SizeCategory::Sedang},
        {71, SizeCategory::Besar}, {90, SizeCategory::Besar}, {91, SizeCategory::Unknown},
    };
    auto out = dirty();
    for (const auto color : colors) {
        for (const auto size : sizes) {
            for (auto green : {0, 500, 1000}) {
                for (auto blue : {0, 500, 1000}) {
                    auto input = measure(color.red, size.mm);
                    input.color.green = green;
                    input.color.blue = blue;
                    for (auto* impl : {&rule, &reordered}) {
                        const auto result = impl->classify(input, out);
                        if (color.maturity != MaturityCategory::Unknown && size.size != SizeCategory::Unknown) {
                            TEST_ASSERT_TRUE(result == ClassifierError::Ok);
                            assertLabels(out, color.maturity, size.size);
                        } else {
                            TEST_ASSERT_TRUE(result == ClassifierError::OutOfDomain);
                            assertCleared(out);
                        }
                    }
                }
            }
        }
    }
    std::printf("CLASSIFICATION_PARTITIONS cases=648 rule_orders=2 classifications=1296\n");
}

void test_each_optical_axis_obeys_half_open_and_endpoint_rules() {
    const auto inf = std::numeric_limits<float>::infinity();
    for (std::size_t channel = 0; channel < 3; ++channel) {
        // Exactly 250 counts becomes 0.25. Move the boundary one float ULP
        // either side; a raw-count step itself cannot represent that ULP.
        for (float cut : {std::nextafter(0.25f, -inf), 0.25f, std::nextafter(0.25f, inf)}) {
            auto settings = kRules;
            settings.rules[0].rgb[0] = settings.rules[1].rgb[0] = settings.rules[2].rgb[0] = {0, 1};
            settings.rules[0].rgb[channel] = {0, cut};
            settings.rules[1].rgb[channel] = {cut, 0.5f};
            settings.rules[2].rgb[channel] = {0.75f, 1.0f};
            const RuleBaselineClassifier rule(settings);
            TEST_ASSERT_TRUE(rule.isReady());
            auto sample = measure();
            auto axis = (&ColorReading::red);
            if (channel == 1) {
                axis = &ColorReading::green;
            } else if (channel == 2) {
                axis = &ColorReading::blue;
            }
            ClassificationResult out;
            sample.color.*axis = 250;
            TEST_ASSERT_TRUE(rule.classify(sample, out) == ClassifierError::Ok);
            assertLabels(out, cut > 0.25f ? MaturityCategory::Mentah : MaturityCategory::SetengahMatang,
                         SizeCategory::Sedang);
            sample.color.*axis = 0;
            TEST_ASSERT_TRUE(rule.classify(sample, out) == ClassifierError::Ok);
            assertLabels(out, MaturityCategory::Mentah, SizeCategory::Sedang);
            sample.color.*axis = 1000;
            TEST_ASSERT_TRUE(rule.classify(sample, out) == ClassifierError::Ok);
            assertLabels(out, MaturityCategory::Matang, SizeCategory::Sedang);
        }
    }
}

void test_rule_configuration_rejects_degenerate_ranges_and_overlap() {
    const auto reject = [](RuleBaselineConfig settings) {
        const RuleBaselineClassifier rule(settings);
        auto out = dirty();
        TEST_ASSERT_FALSE(rule.isReady());
        TEST_ASSERT_EQUAL_STRING("UNINITIALIZED", rule.modelVersion());
        TEST_ASSERT_TRUE(rule.classify(measure(), out) == ClassifierError::ModelNotReady);
        assertCleared(out);
    };
    for (const ChannelBand band : {ChannelBand{0.5f, 0.25f}, ChannelBand{0.25f, 0.25f}, ChannelBand{-0.1f, 0.5f},
                                  ChannelBand{0, 1.1f},
                                  ChannelBand{0, std::numeric_limits<float>::quiet_NaN()}}) {
        auto settings = kRules;
        settings.rules[0].rgb[0] = band;
        reject(settings);
    }
    auto settings = kRules;
    settings.rules[0].rgb[0].upper = std::nextafter(0.25f, 1.0f);
    reject(settings);
    std::reverse(settings.rules.begin(), settings.rules.end());
    reject(settings);
    settings = kRules;
    settings.rules[1].rgb = settings.rules[0].rgb;
    reject(settings);
    settings = kRules;
    settings.rules[1].maturity = settings.rules[0].maturity;
    reject(settings);
    settings = kRules;
    settings.rules[0].maturity = static_cast<MaturityCategory>(127);
    reject(settings);
    for (const char* version : {static_cast<const char*>(nullptr), "", "SYNTHETIC_", "RULE_REAL_V1"}) {
        settings = kRules;
        settings.version = version;
        reject(settings);
    }

    // Intersecting R and B are safe when the G intervals only touch.
    settings = kRules;
    settings.rules[0].rgb = {{{0, 0.5f}, {0, 0.5f}, {0, 1}}};
    settings.rules[1].rgb = {{{0, 0.5f}, {0.5f, 1}, {0, 1}}};
    const RuleBaselineClassifier disjoint(settings);
    TEST_ASSERT_TRUE(disjoint.isReady());
    auto sample = measure();
    sample.color.green = 500;
    ClassificationResult out;
    TEST_ASSERT_TRUE(disjoint.classify(sample, out) == ClassifierError::Ok);
    assertLabels(out, MaturityCategory::SetengahMatang, SizeCategory::Sedang);
}

void test_size_config_domain_cutoffs_and_nearest_echo_partitions() {
    auto settings = kRules;
    settings.calibration.chamber = {120, 0, 20, 100};
    // Numeric values are synthetic. d0 - d defines the independent oracle for alpha=0.
    settings.size = {40, 60, 80, 90};
    const RuleBaselineClassifier rule(settings);
    TEST_ASSERT_TRUE(rule.isReady());
    const struct { float diameter; SizeCategory below, exact, above; } limits[] = {
        {40, SizeCategory::Unknown, SizeCategory::Kecil, SizeCategory::Kecil},
        {60, SizeCategory::Kecil, SizeCategory::Sedang, SizeCategory::Sedang},
        {80, SizeCategory::Sedang, SizeCategory::Sedang, SizeCategory::Besar},
        {90, SizeCategory::Besar, SizeCategory::Besar, SizeCategory::Unknown},
    };
    for (const auto& limit : limits) {
        auto sample = measure();
        for (const float delta : {-0.015625f, 0.0f, 0.015625f}) {
            const float diameter = limit.diameter + delta;
            sample.size.estimatedDiameterMm = diameter;
            sample.size.rawDistanceMm = 120 - diameter;
            const auto expected = delta < 0 ? limit.below : delta > 0 ? limit.above : limit.exact;
            auto out = dirty();
            const auto status = rule.classify(sample, out);
            if (expected == SizeCategory::Unknown) {
                TEST_ASSERT_TRUE(status == ClassifierError::OutOfDomain);
                assertCleared(out);
            } else {
                TEST_ASSERT_TRUE(status == ClassifierError::Ok);
                assertLabels(out, MaturityCategory::Mentah, expected);
            }
        }
    }
    for (auto bands : {SizeBands{40, 80, 60, 90}, SizeBands{40, 60, 60, 90}, SizeBands{0, 60, 80, 90},
                       SizeBands{40, 60, 80, std::numeric_limits<float>::infinity()},
                       SizeBands{40, 60, std::numeric_limits<float>::quiet_NaN(), 90}}) {
        settings.size = bands;
        const RuleBaselineClassifier invalid(settings);
        TEST_ASSERT_FALSE(invalid.isReady());
    }

    // Geometry and rating boundaries are owned by the EC-01 helper.
    settings = kRules;
    settings.calibration.chamber = {4200, 0, 20, 4000};
    settings.size = {200, 1000, 3000, 4180};
    const RuleBaselineClassifier longRange(settings);
    TEST_ASSERT_TRUE(longRange.isReady());
    for (const float endpoint : {20.0f, 4000.0f}) {
        const auto inf = std::numeric_limits<float>::infinity();
        for (const float distance : {std::nextafter(endpoint, -inf), endpoint, std::nextafter(endpoint, inf)}) {
            auto sample = measure();
            sample.size.rawDistanceMm = distance;
            sample.size.estimatedDiameterMm = static_cast<float>(4200.0 - static_cast<double>(distance));
            auto out = dirty();
            const auto result = longRange.classify(sample, out);
            TEST_ASSERT_TRUE(result == (distance < 20 || distance > 4000 ? ClassifierError::InvalidInput :
                                                                        ClassifierError::Ok));
        }
    }
}

void test_rule_corrects_unitless_values_with_snapshot_profile() {
    auto settings = kRules;
    settings.calibration.black.reading = {100, 100, 100, 100, true, 0};
    settings.calibration.white.reading = {500, 500, 500, 500, true, 0};
    const RuleBaselineClassifier classifier(settings);
    TEST_ASSERT_TRUE(classifier.isReady());
    const auto raw = measure(200, 75);
    auto sample = raw;
    sample.color.clear = 300;
    // Independently (200 - 100) / (500 - 100) = 1/4, exactly at the class split.
    settings.rules[1].maturity = MaturityCategory::Matang;
    settings.calibration.black.reading.red = 200;
    settings.version = "SYNTHETIC_EDITED";
    auto out = dirty();
    TEST_ASSERT_TRUE(classifier.classify(sample, out) == ClassifierError::Ok);
    assertLabels(out, MaturityCategory::SetengahMatang, SizeCategory::Besar);
    TEST_ASSERT_EQUAL_UINT16(raw.color.red, sample.color.red);
    for (uint16_t bad : {uint16_t{99}, uint16_t{501}}) {
        sample.color.red = bad;
        TEST_ASSERT_TRUE(classifier.classify(sample, out) == ClassifierError::InvalidInput);
        assertCleared(out);
    }
}
}
