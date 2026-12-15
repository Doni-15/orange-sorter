#pragma once

#include <unity.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <random>

#include "calibration/ColorCalibration.hpp"
#include "calibration/Ec01Diameter.hpp"
#include "config/HardwareConfig.hpp"

namespace {
using namespace orange_sorter;
using hardware::ColorSensorError;

constexpr uint16_t kNominalClip = 21504;
constexpr uint32_t kSeed = 0xEC0105;
constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
constexpr float kInfinity = std::numeric_limits<float>::infinity();
constexpr calibration::SizeCalibration kSyntheticChamber{165.0f, 35.0f, 83.0f, 123.0f};

models::ColorReading equalCounts(uint16_t count) {
    return {count, count, count, count, true, 0};
}

calibration::ColorReference reference(uint16_t count) {
    return {equalCounts(count), 0xEB, 4};
}

void assertColorError(ColorSensorError expected, ColorSensorError actual) {
    TEST_ASSERT_EQUAL_INT(static_cast<int>(expected), static_cast<int>(actual));
}

void assertEmptyCalibrated(const calibration::CalibratedColor& result) {
    TEST_ASSERT_FALSE(result.valid);
    TEST_ASSERT_EQUAL_FLOAT(0, result.red);
    TEST_ASSERT_EQUAL_FLOAT(0, result.green);
    TEST_ASSERT_EQUAL_FLOAT(0, result.blue);
    TEST_ASSERT_EQUAL_FLOAT(0, result.clear);
    TEST_ASSERT_EQUAL_UINT32(0, result.capturedAtMs);
}

void test_color_reference_endpoints_order_and_timestamp() {
    auto black = reference(100);
    auto white = reference(500);
    models::ColorReading input{100, 200, 300, 500, true, 0xFFFFFFFFu};
    calibration::CalibratedColor out{};
    assertColorError(ColorSensorError::Ok, calibration::calibrateColor(input, black, white, out));
    TEST_ASSERT_TRUE(out.valid);
    TEST_ASSERT_EQUAL_FLOAT(0, out.red);
    TEST_ASSERT_EQUAL_FLOAT(0.25f, out.green);
    TEST_ASSERT_EQUAL_FLOAT(0.5f, out.blue);
    TEST_ASSERT_EQUAL_FLOAT(1, out.clear);
    TEST_ASSERT_EQUAL_UINT32(0xFFFFFFFFu, out.capturedAtMs);
    TEST_ASSERT_EQUAL_UINT16(100, black.reading.red);
    TEST_ASSERT_EQUAL_UINT16(500, white.reading.clear);
    TEST_ASSERT_EQUAL_UINT16(200, input.green);
}

void test_invalid_color_reference_and_invalid_input_clear_old_results() {
    const auto black = reference(100);
    const auto white = reference(500);
    const auto sample = equalCounts(300);
    calibration::CalibratedColor out{};
    for (int fault = 0; fault < 8; ++fault) {
        auto b = black;
        auto w = white;
        switch (fault) {
            case 0: w.reading.red = b.reading.red; break;
            case 1: b.reading.green = w.reading.green + 1; break;
            case 2: w.reading.blue = kNominalClip; break;
            case 3: w.atime = 0xFF; break;
            case 4: b.gainX = 1; break;
            case 5: b.reading.valid = false; break;
            case 6: w.reading.valid = false; break;
            case 7: b.reading.clear = 65535; break;
        }
        out = {1, 1, 1, 1, true, 900};
        assertColorError(ColorSensorError::InvalidCalibration, calibration::calibrateColor(sample, b, w, out));
        assertEmptyCalibrated(out);
    }

    auto invalid = sample;
    invalid.valid = false;
    for (const auto input : {equalCounts(99), equalCounts(501), invalid}) {
        out = {1, 1, 1, 1, true, 900};
        assertColorError(ColorSensorError::ReadFailed, calibration::calibrateColor(input, black, white, out));
        assertEmptyCalibrated(out);
    }
    auto clipped = sample;
    clipped.blue = 65535;
    assertColorError(ColorSensorError::Saturated, calibration::calibrateColor(clipped, black, white, out));
    assertEmptyCalibrated(out);
}

void test_color_minimum_span_and_zero_clear() {
    using config::HardwareConfig;
    TEST_ASSERT_EQUAL_UINT16(1024, HardwareConfig::tcsDigitalClippingLimit(0xFF));
    TEST_ASSERT_EQUAL_UINT16(21504, HardwareConfig::tcsDigitalClippingLimit(0xEB));
    TEST_ASSERT_EQUAL_UINT16(43008, HardwareConfig::tcsDigitalClippingLimit(0xD6));
    TEST_ASSERT_EQUAL_UINT16(60000, HardwareConfig::tcsDigitalClippingLimit(0xC0));
    calibration::CalibratedColor out{};
    assertColorError(ColorSensorError::Ok,
                     calibration::calibrateColor(equalCounts(0), reference(0), reference(1), out));
    TEST_ASSERT_TRUE(out.valid);
    TEST_ASSERT_EQUAL_FLOAT(0, out.clear);
    assertColorError(ColorSensorError::Ok,
                     calibration::calibrateColor(equalCounts(21503), reference(21502), reference(21503), out));
    TEST_ASSERT_EQUAL_FLOAT(1, out.clear);
}

void test_color_calibration_translation_and_monotonicity() {
    std::mt19937 generator(kSeed);
    for (int trial = 0; trial < 4096; ++trial) {
        const uint16_t black = generator() % 1500;
        const uint16_t span = 1 + generator() % 18000;
        const uint16_t offset = generator() % (span + 1);
        const uint16_t shift = generator() % 2000;
        const uint16_t next = std::min<uint16_t>(offset + 1, span);
        calibration::CalibratedColor base{}, translated{}, increased{};
        assertColorError(ColorSensorError::Ok, calibration::calibrateColor(
            equalCounts(black + offset), reference(black), reference(black + span), base));
        assertColorError(ColorSensorError::Ok, calibration::calibrateColor(
            equalCounts(black + offset + shift), reference(black + shift),
            reference(black + span + shift), translated));
        assertColorError(ColorSensorError::Ok, calibration::calibrateColor(
            equalCounts(black + next), reference(black), reference(black + span), increased));
        TEST_ASSERT_TRUE_MESSAGE(base.red >= 0 && base.red <= 1 && increased.red >= base.red,
                                 "seed 0xEC0105: monotonic in-domain color");
        TEST_ASSERT_FLOAT_WITHIN(0.000001f, base.red, translated.red);
    }
}

void test_diameter_matches_forward_oracle_vectors() {
    constexpr float distances[] = {120.230835688f, 102.799832687f, 85.711866876f};
    constexpr float diameters[] = {50, 70, 90};
    float outMm = -1;
    for (unsigned i = 0; i < 3; ++i) {
        TEST_ASSERT_TRUE(calibration::estimateEc01DiameterMm(distances[i], kSyntheticChamber, outMm));
        TEST_ASSERT_FLOAT_WITHIN(0.001f, diameters[i], outMm);
    }
    auto vertical = kSyntheticChamber;
    vertical.alphaDeg = 0;
    TEST_ASSERT_TRUE(calibration::estimateEc01DiameterMm(100, vertical, outMm));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 65, outMm);
}

void test_diameter_invalid_and_adjacent_boundaries() {
    using calibration::estimateEc01DiameterMm;
    using calibration::isRatedDistanceMm;
    TEST_ASSERT_FALSE(isRatedDistanceMm(std::nextafter(20.0f, 0.0f)));
    TEST_ASSERT_TRUE(isRatedDistanceMm(20.0f));
    TEST_ASSERT_TRUE(isRatedDistanceMm(std::nextafter(20.0f, kInfinity)));
    TEST_ASSERT_TRUE(isRatedDistanceMm(std::nextafter(4000.0f, 0.0f)));
    TEST_ASSERT_TRUE(isRatedDistanceMm(4000.0f));
    TEST_ASSERT_FALSE(isRatedDistanceMm(std::nextafter(4000.0f, kInfinity)));
    const auto c = kSyntheticChamber;
    const float max = std::numeric_limits<float>::max();
    const float tiny = std::numeric_limits<float>::denorm_min();
    float outMm = -1;
    for (const float bad : {0.0f, -1.0f, kNan, kInfinity, -kInfinity, max, tiny, c.d0Mm,
                            std::nextafter(c.d0Mm, 0.0f), std::nextafter(c.d0Mm, kInfinity),
                            std::nextafter(c.dMinMm, 0.0f), std::nextafter(c.dMaxMm, kInfinity)}) {
        outMm = 70;
        TEST_ASSERT_FALSE(estimateEc01DiameterMm(bad, c, outMm));
        TEST_ASSERT_EQUAL_FLOAT(0, outMm);
    }
    for (const float edge : {c.dMinMm, std::nextafter(c.dMinMm, kInfinity),
                             std::nextafter(c.dMaxMm, 0.0f), c.dMaxMm}) {
        TEST_ASSERT_TRUE(estimateEc01DiameterMm(edge, c, outMm));
        TEST_ASSERT_TRUE(std::isfinite(outMm) && outMm > 0);
    }
    for (const float bad : {kNan, kInfinity, -kInfinity}) {
        for (const auto profile : {calibration::SizeCalibration{bad, 35, 83, 123},
                                   calibration::SizeCalibration{165, bad, 83, 123},
                                   calibration::SizeCalibration{165, 35, bad, 123},
                                   calibration::SizeCalibration{165, 35, 83, bad}}) {
            TEST_ASSERT_FALSE(calibration::isValidSizeCalibration(profile));
        }
    }
    for (const auto profile : {calibration::SizeCalibration{0, 35, 83, 123},
                               calibration::SizeCalibration{-165, 35, 83, 123},
                               calibration::SizeCalibration{165, 90, 83, 123},
                               calibration::SizeCalibration{165, std::nextafter(0.0f, -1.0f), 83, 123},
                               calibration::SizeCalibration{165, std::nextafter(90.0f, kInfinity), 83, 123},
                               calibration::SizeCalibration{165, 35, 83, 83},
                               calibration::SizeCalibration{165, 35, 123, 83},
                               calibration::SizeCalibration{165, 35, 83, 165},
                               calibration::SizeCalibration{165, 35, 83, 166},
                               calibration::SizeCalibration{165, 35, 19, 123},
                               calibration::SizeCalibration{5000, 35, 20, 4001}}) {
        TEST_ASSERT_FALSE(estimateEc01DiameterMm(100, profile, outMm));
        TEST_ASSERT_EQUAL_FLOAT(0, outMm);
    }
    const calibration::SizeCalibration nearRightAngle{165, std::nextafter(90.0f, 0.0f), 83, 123};
    TEST_ASSERT_TRUE(estimateEc01DiameterMm(100, nearRightAngle, outMm));
    TEST_ASSERT_FALSE(estimateEc01DiameterMm(100, {max, 89, 83, 123}, outMm));
    TEST_ASSERT_EQUAL_FLOAT(0, outMm);
}

void test_diameter_monotonicity_and_scaling_against_forward_geometry() {
    std::mt19937 generator(kSeed);
    constexpr double kRadiansPerDegree = 0.017453292519943295;
    for (int trial = 0; trial < 4096; ++trial) {
        const float alpha = static_cast<float>(generator() % 9000) / 100;
        const float diameter = 50.0f + (generator() % 4001) / 100.0f;
        const float d0 = 160.0f + (generator() % 401) / 10.0f;
        const double b = diameter * 0.5;
        const float distance = static_cast<float>(
            std::sqrt(b*b + d0*d0 - 2*b*d0*std::cos(alpha*kRadiansPerDegree)) - b);
        float recovered = 0, largerDistance = 0, scaled = 0;
        TEST_ASSERT_TRUE(calibration::estimateEc01DiameterMm(distance, {d0, alpha, 20, d0 - 1}, recovered));
        TEST_ASSERT_FLOAT_WITHIN_MESSAGE(0.001f, diameter, recovered, "seed 0xEC0105: forward vector");
        TEST_ASSERT_TRUE(calibration::estimateEc01DiameterMm(distance + 0.1f,
                                                           {d0, alpha, 20, d0 - 1}, largerDistance));
        TEST_ASSERT_TRUE(largerDistance < recovered);
        TEST_ASSERT_TRUE(calibration::estimateEc01DiameterMm(2 * distance,
                                                           {2 * d0, alpha, 40, 2 * (d0 - 1)}, scaled));
        TEST_ASSERT_FLOAT_WITHIN(0.002f, 2 * diameter, scaled);
    }
}
}  // namespace
