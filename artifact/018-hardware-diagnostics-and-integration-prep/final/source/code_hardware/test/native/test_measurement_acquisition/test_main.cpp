#include <unity.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <random>
#include <string_view>
#include <type_traits>

#include "application/MeasurementAcquisition.hpp"
#include "models/SortingRecord.hpp"

namespace {
using namespace orange_sorter;
using namespace orange_sorter::application;
using hardware::ColorSensorError;
using hardware::SizeSensorError;
using models::CalibrationOrigin;

constexpr uint32_t kTestSeed = 0x0605A017;
constexpr auto kNaN = std::numeric_limits<float>::quiet_NaN();
constexpr auto kInf = std::numeric_limits<float>::infinity();

AcquisitionProfile syntheticProfile() {
    return {17, CalibrationOrigin::Synthetic,
            {{100, 120, 140, 160, true, 0}, 0xEB, 4},
            {{500, 520, 540, 560, true, 0}, 0xEB, 4},
            {160, 0, 80, 130}};
}

struct Sensors {
    std::array<uint32_t, 6> timestamps{0, 0, 1150, 1160, 1500, 1501};
    ColorSensorError colorStatus = ColorSensorError::Ok;
    SizeSensorError sizeStatus = SizeSensorError::Ok;
    models::ColorReading color{200, 320, 440, 560, true, 1150};
    models::SizeReading size{100, 60, true, 1500};
    calibration::SizeCalibration expectedProfile{160, 0, 80, 130};
    unsigned clockReads = 0;
    unsigned colorCalls = 0;
    unsigned sizeCalls = 0;
    bool writeColor = true;
    bool writeSize = true;

    AcquisitionInputs bind() {
        return {this, readColor, readSize, now};
    }

    void shiftEpoch(uint32_t epoch) {
        for (auto& stamp : timestamps) {
            stamp += epoch;
        }
        color.capturedAtMs += epoch;
        size.capturedAtMs += epoch;
    }

    static ColorSensorError readColor(void* ctx, uint8_t count, models::ColorReading& out) {
        auto& self = *static_cast<Sensors*>(ctx);
        TEST_ASSERT_EQUAL_UINT(2, self.clockReads);
        TEST_ASSERT_EQUAL_UINT(0, self.colorCalls++);
        TEST_ASSERT_EQUAL_UINT8(10, count);
        TEST_ASSERT_EQUAL_UINT(0, self.sizeCalls);
        TEST_ASSERT_FALSE(out.valid);
        if (self.writeColor) {
            out = self.color;
        }
        return self.colorStatus;
    }

    static SizeSensorError readSize(void* ctx, const calibration::SizeCalibration& profile,
                                    models::SizeReading& out) {
        auto& self = *static_cast<Sensors*>(ctx);
        TEST_ASSERT_EQUAL_UINT(4, self.clockReads);
        TEST_ASSERT_EQUAL_UINT(1, self.colorCalls);
        TEST_ASSERT_EQUAL_UINT(0, self.sizeCalls++);
        TEST_ASSERT_EQUAL_FLOAT(self.expectedProfile.d0Mm, profile.d0Mm);
        TEST_ASSERT_EQUAL_FLOAT(self.expectedProfile.alphaDeg, profile.alphaDeg);
        TEST_ASSERT_EQUAL_FLOAT(self.expectedProfile.dMinMm, profile.dMinMm);
        TEST_ASSERT_EQUAL_FLOAT(self.expectedProfile.dMaxMm, profile.dMaxMm);
        TEST_ASSERT_FALSE(out.valid);
        if (self.writeSize) {
            out = self.size;
        }
        return self.sizeStatus;
    }

    static uint32_t now(void* ctx) {
        auto& self = *static_cast<Sensors*>(ctx);
        TEST_ASSERT_TRUE(self.clockReads < self.timestamps.size());
        return self.timestamps[self.clockReads++];
    }
};

void assertError(AcquisitionError expected, const AcquisitionResult& result) {
    TEST_ASSERT_EQUAL_INT(static_cast<int>(expected), static_cast<int>(result.error));
}

void assertDiscarded(const AcquisitionResult& result) {
    const auto& item = result.measurement;
    TEST_ASSERT_FALSE(item.complete || item.color.valid || item.size.valid || result.calibratedColor.valid);
    TEST_ASSERT_EQUAL_UINT32(0, item.provenance.profileId);
    TEST_ASSERT_TRUE(item.provenance.origin == CalibrationOrigin::Unspecified);
    TEST_ASSERT_EQUAL_UINT16(0, item.color.red);
    TEST_ASSERT_EQUAL_UINT16(0, item.color.green);
    TEST_ASSERT_EQUAL_UINT16(0, item.color.blue);
    TEST_ASSERT_EQUAL_UINT16(0, item.color.clear);
    TEST_ASSERT_EQUAL_UINT32(0, item.color.capturedAtMs);
    TEST_ASSERT_EQUAL_FLOAT(0, item.size.rawDistanceMm);
    TEST_ASSERT_EQUAL_FLOAT(0, item.size.estimatedDiameterMm);
    TEST_ASSERT_EQUAL_UINT32(0, item.size.capturedAtMs);
    TEST_ASSERT_EQUAL_FLOAT(0, result.calibratedColor.red);
    TEST_ASSERT_EQUAL_FLOAT(0, result.calibratedColor.green);
    TEST_ASSERT_EQUAL_FLOAT(0, result.calibratedColor.blue);
    TEST_ASSERT_EQUAL_FLOAT(0, result.calibratedColor.clear);
    TEST_ASSERT_EQUAL_UINT32(0, result.calibratedColor.capturedAtMs);
}

uint32_t attemptDuration(const AcquisitionResult& result) {
    TEST_ASSERT_TRUE(result.startedAtMs.has_value() && result.finishedAtMs.has_value());
    return *result.finishedAtMs - *result.startedAtMs;
}

void assertComplete(const AcquisitionResult& result, uint32_t sequenceId, uint32_t profileId = 17) {
    assertError(AcquisitionError::Ok, result);
    TEST_ASSERT_TRUE(result.measurement.complete);
    TEST_ASSERT_TRUE(result.measurement.color.valid && result.measurement.size.valid && result.calibratedColor.valid);
    TEST_ASSERT_EQUAL_UINT32(sequenceId, result.measurement.sequenceId);
    TEST_ASSERT_EQUAL_UINT32(profileId, result.measurement.provenance.profileId);
    TEST_ASSERT_TRUE(result.measurement.provenance.origin == CalibrationOrigin::Synthetic);
    TEST_ASSERT_TRUE(result.colorStatus == ColorSensorError::Ok);
    TEST_ASSERT_TRUE(result.calibrationStatus == ColorSensorError::Ok);
    TEST_ASSERT_TRUE(result.sizeStatus == SizeSensorError::Ok);
}

void test_complete_snapshot_preserves_counts_units_and_optical_values() {
    Sensors sensors;
    MeasurementAcquisition pipeline(sensors.bind());
    const auto result = pipeline.acquire(syntheticProfile());
    assertComplete(result, 1);
    TEST_ASSERT_EQUAL_UINT32(1501, attemptDuration(result));
    const auto& sample = result.measurement;
    TEST_ASSERT_EQUAL_UINT16(200, sample.color.red);
    TEST_ASSERT_EQUAL_UINT16(320, sample.color.green);
    TEST_ASSERT_EQUAL_UINT16(440, sample.color.blue);
    TEST_ASSERT_EQUAL_UINT16(560, sample.color.clear);
    TEST_ASSERT_EQUAL_FLOAT(100, sample.size.rawDistanceMm);
    TEST_ASSERT_EQUAL_FLOAT(60, sample.size.estimatedDiameterMm);
    TEST_ASSERT_EQUAL_UINT32(1150, sample.color.capturedAtMs);
    TEST_ASSERT_EQUAL_UINT32(1500, sample.size.capturedAtMs);
    TEST_ASSERT_EQUAL_FLOAT(0.25, result.calibratedColor.red);
    TEST_ASSERT_EQUAL_FLOAT(0.50, result.calibratedColor.green);
    TEST_ASSERT_EQUAL_FLOAT(0.75, result.calibratedColor.blue);
    TEST_ASSERT_EQUAL_FLOAT(1.0, result.calibratedColor.clear);
    TEST_ASSERT_EQUAL_UINT32(1150, result.calibratedColor.capturedAtMs);
    TEST_ASSERT_EQUAL_UINT(1, sensors.colorCalls);
    TEST_ASSERT_EQUAL_UINT(1, sensors.sizeCalls);

    char row[128]{};
    const int length = std::snprintf(row, sizeof(row), "SYNTHETIC,%lu,%lu,%u,%u,%u,%u,%.1f,%.1f",
        static_cast<unsigned long>(sample.sequenceId),
        static_cast<unsigned long>(sample.provenance.profileId),
        static_cast<unsigned>(sample.color.red), static_cast<unsigned>(sample.color.green),
        static_cast<unsigned>(sample.color.blue), static_cast<unsigned>(sample.color.clear),
        sample.size.rawDistanceMm, sample.size.estimatedDiameterMm);
    TEST_ASSERT_TRUE(length > 0 && static_cast<std::size_t>(length) < sizeof(row));
    TEST_ASSERT_EQUAL_STRING("SYNTHETIC,1,17,200,320,440,560,100.0,60.0", row);
    std::puts(row);
}

void test_exhaustive_sensor_outcomes_are_fail_fast_and_atomic() {
    for (const bool colorOk : {false, true}) {
        for (const bool sizeOk : {false, true}) {
            Sensors sensors;
            sensors.colorStatus = colorOk ? ColorSensorError::Ok : ColorSensorError::ReadFailed;
            sensors.sizeStatus = sizeOk ? SizeSensorError::Ok : SizeSensorError::EchoTimeout;
            MeasurementAcquisition pipeline(sensors.bind());
            const auto result = pipeline.acquire(syntheticProfile());
            TEST_ASSERT_EQUAL_UINT(1, sensors.colorCalls);
            TEST_ASSERT_EQUAL_UINT(colorOk ? 1 : 0, sensors.sizeCalls);
            TEST_ASSERT_TRUE(result.colorStatus == sensors.colorStatus);
            if (!colorOk) {
                assertError(AcquisitionError::ColorReadFailed, result);
                TEST_ASSERT_FALSE(result.sizeStatus || result.calibrationStatus);
                assertDiscarded(result);
            } else if (!sizeOk) {
                assertError(AcquisitionError::SizeReadFailed, result);
                TEST_ASSERT_TRUE(result.sizeStatus == SizeSensorError::EchoTimeout);
                assertDiscarded(result);
            } else {
                assertComplete(result, 1);
            }
        }
    }
}

void test_reused_output_repeated_failures_and_recovery() {
    Sensors sensors;
    MeasurementAcquisition pipeline(sensors.bind());
    const auto profile = syntheticProfile();
    auto output = pipeline.acquire(profile);
    assertComplete(output, 1);
    const auto prior = output;
    for (uint32_t attempt = 2; attempt <= 8; ++attempt) {
        sensors = {};
        if (attempt == 2) {
            sensors.sizeStatus = SizeSensorError::EchoTimeout;
        } else {
            sensors.colorStatus = ColorSensorError::NotInitialized;
            sensors.writeColor = false;
        }
        output = pipeline.acquire(profile);
        assertError(attempt == 2 ? AcquisitionError::SizeReadFailed : AcquisitionError::ColorReadFailed, output);
        TEST_ASSERT_EQUAL_UINT32(attempt, output.measurement.sequenceId);
        assertDiscarded(output);
    }
    sensors = {};
    assertComplete(pipeline.acquire(profile), 9);
    assertComplete(prior, 1);
}

void test_invalid_binding_and_provenance_never_call_sensors() {
    Sensors sensors;
    for (unsigned missing = 0; missing < 4; ++missing) {
        auto inputs = sensors.bind();
        switch (missing) {
            case 0: inputs.context = nullptr; break;
            case 1: inputs.readAveraged = nullptr; break;
            case 2: inputs.readSize = nullptr; break;
            case 3: inputs.uptimeMs = nullptr; break;
        }
        MeasurementAcquisition pipeline(inputs);
        const auto first = pipeline.acquire(syntheticProfile());
        assertError(AcquisitionError::InvalidBinding, first);
        TEST_ASSERT_EQUAL_UINT32(1, first.measurement.sequenceId);
        TEST_ASSERT_EQUAL_UINT32(2, pipeline.acquire(syntheticProfile()).measurement.sequenceId);
        TEST_ASSERT_FALSE(first.startedAtMs || first.finishedAtMs || first.colorStatus || first.sizeStatus);
        TEST_ASSERT_EQUAL_UINT(0, sensors.clockReads);
        assertDiscarded(first);
    }

    MeasurementAcquisition pipeline(sensors.bind());
    for (const auto origin : {CalibrationOrigin::Unspecified, CalibrationOrigin::Provisional,
                              CalibrationOrigin::Physical, static_cast<CalibrationOrigin>(255)}) {
        sensors = {};
        auto profile = syntheticProfile();
        profile.origin = origin;
        const auto result = pipeline.acquire(profile);
        assertError(AcquisitionError::ProfileNotAllowed, result);
        TEST_ASSERT_TRUE(result.startedAtMs && result.finishedAtMs);
        TEST_ASSERT_EQUAL_UINT(0, sensors.colorCalls + sensors.sizeCalls);
        assertDiscarded(result);
    }
    auto profile = syntheticProfile();
    sensors = {};
    profile.profileId = 0;
    const auto result = pipeline.acquire(profile);
    assertError(AcquisitionError::InvalidProfile, result);
    TEST_ASSERT_EQUAL_UINT(0, sensors.colorCalls + sensors.sizeCalls);
    assertDiscarded(result);
}

void test_invalid_geometry_and_optical_profile_reject_before_ping() {
    Sensors sensors;
    MeasurementAcquisition pipeline(sensors.bind());
    for (const auto invalid : {
            calibration::SizeCalibration{kNaN, 0, 80, 130}, {0, 0, 80, 130}, {160, 90, 80, 130},
            {160, -1, 80, 130}, {160, 0, 130, 80}, {160, 0, 80, 160}, {160, 0, 80, kInf}}) {
        sensors = {};
        auto profile = syntheticProfile();
        profile.size = invalid;
        const auto result = pipeline.acquire(profile);
        assertError(AcquisitionError::InvalidProfile, result);
        TEST_ASSERT_EQUAL_UINT(0, sensors.colorCalls + sensors.sizeCalls);
        assertDiscarded(result);
    }
    for (unsigned fault = 0; fault < 6; ++fault) {
        sensors = {};
        auto profile = syntheticProfile();
        switch (fault) {
            case 0: profile.white.atime = 0xF0; break;
            case 1: profile.black.gainX = 16; break;
            case 2: profile.white.reading.valid = false; break;
            case 3: profile.white.reading.red = 100; break;
            case 4: profile.white.reading.red = 99; break;
            case 5: profile.white.reading.red = 21504; break;
        }
        const auto result = pipeline.acquire(profile);
        assertError(AcquisitionError::InvalidProfile, result);
        TEST_ASSERT_TRUE(result.calibrationStatus == ColorSensorError::InvalidCalibration);
        TEST_ASSERT_EQUAL_UINT(1, sensors.colorCalls);
        TEST_ASSERT_EQUAL_UINT(0, sensors.sizeCalls);
        assertDiscarded(result);
    }
}

void test_invalid_color_and_optical_bracket_boundaries() {
    Sensors sensors;
    MeasurementAcquisition pipeline(sensors.bind());
    for (const uint16_t count : {21503, 21504, 21505}) {
        sensors = {};
        auto profile = syntheticProfile();
        profile.white.reading.red = 21503;
        sensors.color.red = count;
        const auto result = pipeline.acquire(profile);
        if (count == 21503) {
            assertComplete(result, 1);
            TEST_ASSERT_EQUAL_FLOAT(1, result.calibratedColor.red);
        } else {
            assertError(AcquisitionError::InvalidColor, result);
            TEST_ASSERT_TRUE(result.calibrationStatus == ColorSensorError::Saturated);
            TEST_ASSERT_EQUAL_UINT(0, sensors.sizeCalls);
            assertDiscarded(result);
        }
    }
    sensors = {};
    sensors.color.valid = false;
    const auto badFlag = pipeline.acquire(syntheticProfile());
    assertError(AcquisitionError::InvalidColor, badFlag);
    TEST_ASSERT_FALSE(badFlag.calibrationStatus);
    assertDiscarded(badFlag);
    sensors = {};
    sensors.color.clear = 0;
    const auto outside = pipeline.acquire(syntheticProfile());
    assertError(AcquisitionError::ColorCalibrationFailed, outside);
    TEST_ASSERT_TRUE(outside.calibrationStatus == ColorSensorError::ReadFailed);
    TEST_ASSERT_EQUAL_UINT(0, sensors.sizeCalls);
    assertDiscarded(outside);
    sensors = {};
    sensors.color.clear = 0;
    auto profile = syntheticProfile();
    profile.black.reading.clear = 0;
    const auto zero = pipeline.acquire(profile);
    assertComplete(zero, 6);
    TEST_ASSERT_EQUAL_FLOAT(0, zero.calibratedColor.clear);
}

void test_numeric_size_validation_and_exact_pair_contract() {
    Sensors sensors;
    MeasurementAcquisition pipeline(sensors.bind());
    const auto profile = syntheticProfile();
    for (const float value : {kNaN, kInf, -kInf, 0.0f, -0.0f, -1.0f,
                             std::numeric_limits<float>::denorm_min(), std::numeric_limits<float>::max()}) {
        for (const bool corruptDistance : {false, true}) {
            sensors = {};
            if (corruptDistance) {
                sensors.size.rawDistanceMm = value;
            } else {
                sensors.size.estimatedDiameterMm = value;
            }
            const auto result = pipeline.acquire(profile);
            assertError(AcquisitionError::InvalidSize, result);
            TEST_ASSERT_TRUE(result.sizeStatus == SizeSensorError::Ok);
            assertDiscarded(result);
        }
    }
    for (const float wrong : {1.0f, 59.0f, std::nextafter(60.0f, kInf)}) {
        sensors = {};
        sensors.size.estimatedDiameterMm = wrong;
        const auto result = pipeline.acquire(profile);
        assertError(AcquisitionError::InvalidSize, result);
        assertDiscarded(result);
    }
    sensors = {};
    sensors.size.valid = false;
    const auto badFlag = pipeline.acquire(profile);
    assertError(AcquisitionError::InvalidSize, badFlag);
    assertDiscarded(badFlag);
}

void test_size_window_endpoints_are_inclusive() {
    for (const float distance : {80.0f, std::nextafter(80.0f, 0.0f), 130.0f,
                                 std::nextafter(130.0f, kInf), std::nextafter(160.0f, 0.0f), 160.0f}) {
        Sensors sensors;
        sensors.size.rawDistanceMm = distance;
        sensors.size.estimatedDiameterMm = 160.0f - distance;
        MeasurementAcquisition pipeline(sensors.bind());
        const auto result = pipeline.acquire(syntheticProfile());
        if (distance == 80.0f || distance == 130.0f) {
            assertComplete(result, 1);
        } else {
            assertError(AcquisitionError::InvalidSize, result);
            assertDiscarded(result);
        }
    }
}

void test_invalid_status_and_unwritten_output_cannot_pass() {
    Sensors sensors;
    MeasurementAcquisition pipeline(sensors.bind());
    sensors.colorStatus = static_cast<ColorSensorError>(255);
    const auto badColor = pipeline.acquire(syntheticProfile());
    assertError(AcquisitionError::ColorReadFailed, badColor);
    TEST_ASSERT_TRUE(badColor.colorStatus == static_cast<ColorSensorError>(255));
    assertDiscarded(badColor);
    sensors = {};
    sensors.sizeStatus = static_cast<SizeSensorError>(255);
    const auto badSize = pipeline.acquire(syntheticProfile());
    assertError(AcquisitionError::SizeReadFailed, badSize);
    TEST_ASSERT_TRUE(badSize.sizeStatus == static_cast<SizeSensorError>(255));
    assertDiscarded(badSize);
    for (const bool unwrittenColor : {false, true}) {
        sensors = {};
        sensors.writeColor = !unwrittenColor;
        sensors.writeSize = unwrittenColor;
        const auto result = pipeline.acquire(syntheticProfile());
        assertError(unwrittenColor ? AcquisitionError::InvalidColor : AcquisitionError::InvalidSize, result);
        assertDiscarded(result);
    }
}

void test_sensor_capture_windows_and_epoch_are_checked() {
    for (const bool colorStage : {false, true}) {
        for (unsigned point = 0; point < 4; ++point) {
            Sensors sensors;
            sensors.timestamps[1] = 20;
            const uint32_t start = sensors.timestamps[colorStage ? 1 : 3];
            const uint32_t end = sensors.timestamps[colorStage ? 2 : 4];
            const uint32_t candidates[] = {start - 1, start, end, end + 1};
            (colorStage ? sensors.color.capturedAtMs : sensors.size.capturedAtMs) = candidates[point];
            MeasurementAcquisition pipeline(sensors.bind());
            const auto result = pipeline.acquire(syntheticProfile());
            if (point == 1 || point == 2) {
                assertComplete(result, 1);
            } else {
                assertError(AcquisitionError::TimestampMismatch, result);
                TEST_ASSERT_EQUAL_UINT(colorStage ? 0 : 1, sensors.sizeCalls);
                assertDiscarded(result);
            }
        }
    }
    Sensors sensors;
    // A previous color timestamp cannot stand for the later size window.
    sensors.size.capturedAtMs = sensors.color.capturedAtMs;
    MeasurementAcquisition pipeline(sensors.bind());
    assertError(AcquisitionError::TimestampMismatch, pipeline.acquire(syntheticProfile()));
    sensors = {};
    sensors.timestamps.fill(123);
    sensors.color.capturedAtMs = sensors.size.capturedAtMs = 123;
    assertComplete(pipeline.acquire(syntheticProfile()), 2);
}

void test_attempt_ids_roll_over_through_rejection_timeout_and_success() {
    static_assert(!std::is_copy_constructible_v<MeasurementAcquisition>);
    static_assert(!std::is_copy_assignable_v<MeasurementAcquisition>);
    Sensors sensors;
    MeasurementAcquisition zero(sensors.bind(), 0);
    assertComplete(zero.acquire(syntheticProfile()), 1);

    sensors = {};
    MeasurementAcquisition pipeline(sensors.bind(), UINT32_MAX - 1);
    auto profile = syntheticProfile();
    profile.profileId = 0;
    const auto invalid = pipeline.acquire(profile);
    assertError(AcquisitionError::InvalidProfile, invalid);
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX - 1, invalid.measurement.sequenceId);

    sensors = {};
    sensors.timestamps[2] = sensors.timestamps[3] = 2500;
    const auto expired = pipeline.acquire(syntheticProfile());
    assertError(AcquisitionError::DeadlineExceeded, expired);
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, expired.measurement.sequenceId);
    sensors = {};
    assertComplete(pipeline.acquire(syntheticProfile()), 1);
    sensors = {};
    assertComplete(pipeline.acquire(syntheticProfile()), 2);
}

void test_provenance_survives_copy_assignment_and_profile_change() {
    Sensors sensors;
    MeasurementAcquisition pipeline(sensors.bind());
    auto profile = syntheticProfile();
    const auto first = pipeline.acquire(profile);
    assertComplete(first, 1);
    const models::FruitMeasurement copy = first.measurement;
    models::SortingRecord record{};
    record.measurement = copy;
    TEST_ASSERT_EQUAL_UINT32(1, record.measurement.sequenceId);
    TEST_ASSERT_EQUAL_UINT32(17, record.measurement.provenance.profileId);
    TEST_ASSERT_TRUE(record.measurement.provenance.origin == CalibrationOrigin::Synthetic);
    models::FruitMeasurement oldAggregate{1, {}, {}, false};
    TEST_ASSERT_TRUE(oldAggregate.provenance.origin == CalibrationOrigin::Unspecified);

    sensors = {};
    profile.profileId = 18;
    profile.size.d0Mm = 170;
    profile.white.reading.red = 600;
    sensors.expectedProfile = profile.size;
    sensors.size.estimatedDiameterMm = 70;
    const auto second = pipeline.acquire(profile);
    assertComplete(second, 2, 18);
    TEST_ASSERT_EQUAL_UINT16(200, second.measurement.color.red);
    TEST_ASSERT_EQUAL_FLOAT(0.2, second.calibratedColor.red);
    TEST_ASSERT_EQUAL_FLOAT(70, second.measurement.size.estimatedDiameterMm);
    TEST_ASSERT_EQUAL_UINT16(600, profile.white.reading.red);
    TEST_ASSERT_EQUAL_FLOAT(170, profile.size.d0Mm);
    TEST_ASSERT_EQUAL_UINT32(17, record.measurement.provenance.profileId);
    assertComplete(first, 1);

    sensors = {};
    profile.profileId = 19;
    profile.size = {160, 60, 80, 130};
    sensors.expectedProfile = profile.size;
    // Independent oracle: cos(60 degrees) = 1/2, d = d0 / 2, D = 3*d0 / 4.
    sensors.size.rawDistanceMm = 80;
    sensors.size.estimatedDiameterMm = 120;
    const auto oblique = pipeline.acquire(profile);
    assertComplete(oblique, 3, 19);
    TEST_ASSERT_EQUAL_FLOAT(120, oblique.measurement.size.estimatedDiameterMm);
}

void test_attempt_uses_one_frozen_profile_across_both_callbacks() {
    auto profile = syntheticProfile();
    struct Context {
        Sensors sensors;
        AcquisitionProfile* callerProfile;
    } context{{}, &profile};
    AcquisitionInputs inputs{
        &context,
        [](void* opaque, uint8_t count, models::ColorReading& out) {
            auto& bound = *static_cast<Context*>(opaque);
            const auto status = Sensors::readColor(&bound.sensors, count, out);
            // Imitate a caller replacing its profile through an alias during a callback.
            bound.callerProfile->profileId = 18;
            bound.callerProfile->white.reading.red = 600;
            bound.callerProfile->size.d0Mm = 170;
            return status;
        },
        [](void* opaque, const calibration::SizeCalibration& size, models::SizeReading& out) {
            return Sensors::readSize(&static_cast<Context*>(opaque)->sensors, size, out);
        },
        [](void* opaque) { return Sensors::now(&static_cast<Context*>(opaque)->sensors); },
    };
    MeasurementAcquisition pipeline(inputs);
    const auto result = pipeline.acquire(profile);
    assertComplete(result, 1, 17);
    TEST_ASSERT_EQUAL_FLOAT(0.25, result.calibratedColor.red);
    TEST_ASSERT_EQUAL_FLOAT(60, result.measurement.size.estimatedDiameterMm);
    TEST_ASSERT_EQUAL_UINT32(18, profile.profileId);
}

void test_publication_deadline_and_both_success_but_late() {
    for (const auto edge : {2499u, 2500u, 2501u}) {
        Sensors sensors;
        sensors.timestamps[4] = edge - 1;
        sensors.timestamps[5] = edge;
        sensors.size.capturedAtMs = edge - 1;
        MeasurementAcquisition pipeline(sensors.bind());
        const auto result = pipeline.acquire(syntheticProfile());
        TEST_ASSERT_EQUAL_UINT32(edge, attemptDuration(result));
        TEST_ASSERT_TRUE(result.colorStatus == ColorSensorError::Ok && result.sizeStatus == SizeSensorError::Ok);
        if (edge == 2499) {
            assertComplete(result, 1);
        } else {
            assertError(AcquisitionError::DeadlineExceeded, result);
            assertDiscarded(result);
        }
    }
}

void test_phase_admission_reserves_remaining_time() {
    for (const auto admission : {499u, 500u, 501u}) {
        Sensors sensors;
        sensors.timestamps[1] = admission;
        MeasurementAcquisition pipeline(sensors.bind());
        const auto result = pipeline.acquire(syntheticProfile());
        if (admission <= 500) {
            assertComplete(result, 1);
        } else {
            assertError(AcquisitionError::DeadlineExceeded, result);
            TEST_ASSERT_EQUAL_UINT(0, sensors.colorCalls + sensors.sizeCalls);
            assertDiscarded(result);
        }
    }
    for (const auto admission : {1999u, 2000u, 2001u}) {
        Sensors sensors;
        sensors.timestamps[3] = admission;
        sensors.timestamps[4] = sensors.timestamps[5] = 2100;
        sensors.size.capturedAtMs = 2100;
        MeasurementAcquisition pipeline(sensors.bind());
        const auto result = pipeline.acquire(syntheticProfile());
        if (admission <= 2000) {
            assertComplete(result, 1);
        } else {
            assertError(AcquisitionError::DeadlineExceeded, result);
            TEST_ASSERT_EQUAL_UINT(1, sensors.colorCalls);
            TEST_ASSERT_EQUAL_UINT(0, sensors.sizeCalls);
            TEST_ASSERT_FALSE(result.sizeStatus);
            assertDiscarded(result);
        }
    }

    Sensors sensors;
    sensors.timestamps[3] = sensors.timestamps[4] = 2500;
    MeasurementAcquisition pipeline(sensors.bind());
    const auto result = pipeline.acquire(syntheticProfile());
    assertError(AcquisitionError::DeadlineExceeded, result);
    TEST_ASSERT_EQUAL_UINT(1, sensors.colorCalls);
    TEST_ASSERT_EQUAL_UINT(0, sensors.sizeCalls);
}

void test_clock_rollover_timeout_blocking_duration_and_recovery() {
    for (const auto offsetBeforeWrap : {1150u, 1155u, 1500u}) {
        Sensors sensors;
        sensors.shiftEpoch(0u - offsetBeforeWrap);
        MeasurementAcquisition pipeline(sensors.bind());
        const auto result = pipeline.acquire(syntheticProfile());
        assertComplete(result, 1);
        TEST_ASSERT_EQUAL_UINT32(1501, attemptDuration(result));
        if (offsetBeforeWrap == 1150) {
            TEST_ASSERT_EQUAL_UINT32(0, result.measurement.color.capturedAtMs);
        }
        if (offsetBeforeWrap == 1500) {
            TEST_ASSERT_EQUAL_UINT32(0, result.measurement.size.capturedAtMs);
        }
    }
    Sensors sensors;
    MeasurementAcquisition pipeline(sensors.bind(), UINT32_MAX);
    for (const auto duration : {2849u, 2850u, 2851u, 3100u}) {
        sensors = {};
        sensors.timestamps[1] = 500;
        sensors.timestamps[2] = sensors.timestamps[3] = duration;
        sensors.colorStatus = duration % 2 ? ColorSensorError::ReadFailed : ColorSensorError::Ok;
        sensors.shiftEpoch(UINT32_MAX - 600u);
        const auto result = pipeline.acquire(syntheticProfile());
        assertError(AcquisitionError::DeadlineExceeded, result);
        TEST_ASSERT_EQUAL_UINT32(duration, attemptDuration(result));
        TEST_ASSERT_TRUE(result.colorStatus == sensors.colorStatus);
        TEST_ASSERT_FALSE(result.sizeStatus);
        TEST_ASSERT_EQUAL_UINT(0, sensors.sizeCalls);
        assertDiscarded(result);
    }
    sensors = {};
    sensors.timestamps[4] = sensors.timestamps[5] = 2500;
    sensors.sizeStatus = SizeSensorError::EchoTimeout;
    sensors.shiftEpoch(UINT32_MAX - 1300u);
    const auto lateSize = pipeline.acquire(syntheticProfile());
    assertError(AcquisitionError::DeadlineExceeded, lateSize);
    TEST_ASSERT_TRUE(lateSize.sizeStatus == SizeSensorError::EchoTimeout);
    TEST_ASSERT_EQUAL_UINT32(2500, attemptDuration(lateSize));
    assertDiscarded(lateSize);
    sensors = {};
    assertComplete(pipeline.acquire(syntheticProfile()), 5);
}

void test_clock_regressions_and_unsigned_out_of_horizon() {
    Sensors sensors;
    MeasurementAcquisition pipeline(sensors.bind());
    sensors.timestamps[3] = 1100;
    const auto backwards = pipeline.acquire(syntheticProfile());
    assertError(AcquisitionError::TimestampMismatch, backwards);
    TEST_ASSERT_EQUAL_UINT(0, sensors.sizeCalls);
    assertDiscarded(backwards);
    sensors = {};
    sensors.timestamps[0] = 100;
    sensors.timestamps[1] = sensors.timestamps[2] = 99;
    const auto outsideHorizon = pipeline.acquire(syntheticProfile());
    assertError(AcquisitionError::DeadlineExceeded, outsideHorizon);
    TEST_ASSERT_EQUAL_UINT(0, sensors.colorCalls);
    assertDiscarded(outsideHorizon);
}

void test_seeded_mixed_faults_and_timing_use_independent_oracle() {
    Sensors sensors;
    MeasurementAcquisition pipeline(sensors.bind());
    std::mt19937 random(kTestSeed);
    for (uint32_t attempt = 1; attempt <= 1024; ++attempt) {
        sensors = {};
        auto profile = syntheticProfile();
        const uint32_t colorLatency = 50 + random() % 1600;
        const uint32_t sizeLatency = 40 + random() % 480;
        const uint32_t end = colorLatency + sizeLatency + random() % 550;
        sensors.timestamps = {0, 0, colorLatency, colorLatency, colorLatency + sizeLatency, end};
        sensors.color.capturedAtMs = colorLatency;
        sensors.size.capturedAtMs = colorLatency + sizeLatency;
        const auto fault = random() % 8;
        switch (fault) {
            case 1: profile.profileId = 0; break;
            case 2: sensors.colorStatus = ColorSensorError::ReadFailed; break;
            case 3: sensors.color.capturedAtMs = UINT32_MAX; break;
            case 4: sensors.sizeStatus = SizeSensorError::EchoTimeout; break;
            case 5: sensors.size.estimatedDiameterMm = -1; break;
            case 6: ++sensors.size.capturedAtMs; break;
            default: break;
        }
        sensors.shiftEpoch(static_cast<uint32_t>(random()));
        auto expected = AcquisitionError::Ok;
        switch (fault) {
            case 1: expected = AcquisitionError::InvalidProfile; break;
            case 2: expected = AcquisitionError::ColorReadFailed; break;
            case 3: expected = AcquisitionError::TimestampMismatch; break;
            default:
                if (end >= 2500) {
                    expected = AcquisitionError::DeadlineExceeded;
                } else if (fault == 4) {
                    expected = AcquisitionError::SizeReadFailed;
                } else if (fault == 5) {
                    expected = AcquisitionError::InvalidSize;
                } else if (fault == 6) {
                    expected = AcquisitionError::TimestampMismatch;
                }
        }
        const auto result = pipeline.acquire(profile);
        char context[96]{};
        std::snprintf(context, sizeof(context), "seed=0x%08lx attempt=%lu fault=%lu elapsed=%lu",
                      static_cast<unsigned long>(kTestSeed), static_cast<unsigned long>(attempt),
                      static_cast<unsigned long>(fault), static_cast<unsigned long>(end));
        TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(expected), static_cast<int>(result.error), context);
        TEST_ASSERT_EQUAL_UINT32(attempt, result.measurement.sequenceId);
        if (expected == AcquisitionError::Ok) {
            assertComplete(result, attempt);
        } else {
            assertDiscarded(result);
        }
    }
}
}  // namespace

#include "driver_integration.hpp"

void setUp() {}
void tearDown() {}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_complete_snapshot_preserves_counts_units_and_optical_values);
    RUN_TEST(test_exhaustive_sensor_outcomes_are_fail_fast_and_atomic);
    RUN_TEST(test_reused_output_repeated_failures_and_recovery);
    RUN_TEST(test_invalid_binding_and_provenance_never_call_sensors);
    RUN_TEST(test_invalid_geometry_and_optical_profile_reject_before_ping);
    RUN_TEST(test_invalid_color_and_optical_bracket_boundaries);
    RUN_TEST(test_numeric_size_validation_and_exact_pair_contract);
    RUN_TEST(test_size_window_endpoints_are_inclusive);
    RUN_TEST(test_invalid_status_and_unwritten_output_cannot_pass);
    RUN_TEST(test_sensor_capture_windows_and_epoch_are_checked);
    RUN_TEST(test_attempt_ids_roll_over_through_rejection_timeout_and_success);
    RUN_TEST(test_provenance_survives_copy_assignment_and_profile_change);
    RUN_TEST(test_attempt_uses_one_frozen_profile_across_both_callbacks);
    RUN_TEST(test_publication_deadline_and_both_success_but_late);
    RUN_TEST(test_phase_admission_reserves_remaining_time);
    RUN_TEST(test_clock_rollover_timeout_blocking_duration_and_recovery);
    RUN_TEST(test_clock_regressions_and_unsigned_out_of_horizon);
    RUN_TEST(test_seeded_mixed_faults_and_timing_use_independent_oracle);
    RUN_TEST(test_driver_pair_acquires_ten_frames_and_five_spaced_pings);
    RUN_TEST(test_driver_partial_i2c_fault_recovers_only_after_caller_reinitializes);
    RUN_TEST(test_driver_echo_faults_and_late_cleanup_return_without_new_sensor_call);
    RUN_TEST(test_driver_late_cleanup_failure_preserves_reinitialization_contract);
    return UNITY_END();
}
