#include <unity.h>

#include <Arduino.h>
#include <Wire.h>

#include "hardware/ColorSensor.hpp"

using orange_sorter::hardware::ColorSensor;
using orange_sorter::hardware::ColorSensorError;
using orange_sorter::models::ColorReading;

void setUp() {
    Wire = {};
    test_clock::uptimeMs = 0;
    test_clock::waitedUs = 0;
}

void tearDown() {}

void assertResult(ColorSensorError expected, ColorSensorError actual) {
    TEST_ASSERT_EQUAL_INT(static_cast<int>(expected), static_cast<int>(actual));
}

void assertExchanges() {
    TEST_ASSERT_TRUE(Wire.matched);
    TEST_ASSERT_TRUE(Wire.expected.empty());
}

void expectNominalInit() {
    Wire.expected = {
        {{}}, {{0x92}, 1, {0x44}},
        {{0x80, 0x01}}, {{0x81, 0xEB}}, {{0x8F, 0x01}}, {{0x80, 0x03}},
    };
}

void initialize(ColorSensor& sensor) {
    expectNominalInit();
    assertResult(ColorSensorError::Ok, sensor.begin());
    assertExchanges();
}

void expectReading(uint8_t clearLow, uint8_t clearHigh) {
    Wire.expected = {
        {{0x93}, 1, {0x01}},
        {{0xB4}, 2, {clearLow, clearHigh}},
        {{0xB6}, 2, {0x34, 0x12}},
        {{0xB8}, 2, {0x78, 0x23}},
        {{0xBA}, 2, {0xBA, 0x34}},
    };
}

void assertEmptyReading(const ColorReading& reading) {
    TEST_ASSERT_FALSE(reading.valid);
    TEST_ASSERT_EQUAL_UINT16(0, reading.clear);
    TEST_ASSERT_EQUAL_UINT16(0, reading.red);
    TEST_ASSERT_EQUAL_UINT16(0, reading.green);
    TEST_ASSERT_EQUAL_UINT16(0, reading.blue);
    TEST_ASSERT_EQUAL_UINT32(0, reading.capturedAtMs);
}

void test_read_before_init_clears_output_and_does_not_use_bus() {
    ColorSensor sensor;
    ColorReading reading{1, 2, 3, 4, true, 5};
    TEST_ASSERT_FALSE(sensor.isReady());
    assertResult(ColorSensorError::NotInitialized, sensor.readRaw(reading));
    assertEmptyReading(reading);
    assertExchanges();
}

void test_begin_configures_bus_sensor_and_probes_readiness() {
    ColorSensor sensor;
    initialize(sensor);
    TEST_ASSERT_EQUAL_INT(21, Wire.sda);
    TEST_ASSERT_EQUAL_INT(22, Wire.scl);
    TEST_ASSERT_EQUAL_UINT32(100000, Wire.clockHz);
    const uint32_t powerOnAtUs = Wire.transferTimesUs[2];  // Follows the probe and ID read.
    const uint32_t adcEnabledAtUs = Wire.transferTimesUs.back();
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(2400, adcEnabledAtUs - powerOnAtUs);
    Wire.expected = {{{}}, {{}, 0, {}, 2}};
    TEST_ASSERT_TRUE(sensor.isReady());
    TEST_ASSERT_FALSE(sensor.isReady());
    assertExchanges();
}

void test_begin_rejects_wrong_id_absent_device_and_bus_failure() {
    ColorSensor sensor;
    Wire.expected = {{{}}, {{0x92}, 1, {0x4D}}};
    assertResult(ColorSensorError::DeviceNotFound, sensor.begin());
    assertExchanges();
    Wire.expected = {{{}, 0, {}, 2}};
    assertResult(ColorSensorError::DeviceNotFound, sensor.begin());
    assertExchanges();
    Wire.expected = {{{}, 0, {}, 5}};
    assertResult(ColorSensorError::ReadFailed, sensor.begin());
    assertExchanges();
    Wire.beginSucceeds = false;
    assertResult(ColorSensorError::ReadFailed, sensor.begin());
    TEST_ASSERT_FALSE(sensor.isReady());
    assertExchanges();
}

void test_incomplete_id_read_fails_initialization() {
    ColorSensor sensor;
    Wire.expected = {{{}}, {{0x92}, 1}};
    assertResult(ColorSensorError::ReadFailed, sensor.begin());
    TEST_ASSERT_FALSE(sensor.isReady());
    assertExchanges();
}

void test_config_write_failure_invalidates_initialization_and_begin_recovers() {
    ColorSensor sensor;
    initialize(sensor);
    Wire.expected = {
        {{}}, {{0x92}, 1, {0x44}}, {{0x80, 0x01}}, {{0x81, 0xEB}, 0, {}, 3},
    };
    assertResult(ColorSensorError::ReadFailed, sensor.begin());
    TEST_ASSERT_FALSE(sensor.isReady());
    assertExchanges();
    initialize(sensor);
}

void test_adc_enable_write_failure_leaves_sensor_uninitialized_until_begin_succeeds() {
    ColorSensor sensor;
    initialize(sensor);
    ColorReading reading{1, 2, 3, 4, true, 5};

    expectNominalInit();
    Wire.expected.back().status = 5;
    assertResult(ColorSensorError::ReadFailed, sensor.begin());
    TEST_ASSERT_FALSE(sensor.isReady());
    assertResult(ColorSensorError::NotInitialized, sensor.readRaw(reading));
    assertEmptyReading(reading);
    assertExchanges();

    initialize(sensor);
    expectReading(0xCD, 0x12);
    assertResult(ColorSensorError::Ok, sensor.readRaw(reading));
    TEST_ASSERT_TRUE(reading.valid);
    assertExchanges();
}

void test_avalid_low_clears_reading_then_recovers_without_reinit() {
    ColorSensor sensor;
    initialize(sensor);
    ColorReading reading{1, 2, 3, 4, true, 5};
    Wire.expected = {{{0x93}, 1, {0x00}}};
    assertResult(ColorSensorError::ReadFailed, sensor.readRaw(reading));
    assertEmptyReading(reading);
    assertExchanges();
    expectReading(0xCD, 0x12);
    assertResult(ColorSensorError::Ok, sensor.readRaw(reading));
    TEST_ASSERT_TRUE(reading.valid);
    assertExchanges();
}

void test_little_endian_words_and_uptime() {
    ColorSensor sensor;
    initialize(sensor);
    ColorReading reading;
    expectReading(0xCD, 0x12);
    test_clock::uptimeMs = 123456;
    assertResult(ColorSensorError::Ok, sensor.readRaw(reading));
    TEST_ASSERT_TRUE(reading.valid);
    TEST_ASSERT_EQUAL_HEX16(0x12CD, reading.clear);
    TEST_ASSERT_EQUAL_HEX16(0x1234, reading.red);
    TEST_ASSERT_EQUAL_HEX16(0x2378, reading.green);
    TEST_ASSERT_EQUAL_HEX16(0x34BA, reading.blue);
    TEST_ASSERT_EQUAL_UINT32(123456, reading.capturedAtMs);
    assertExchanges();
}

void test_clear_clipping_boundary_and_recovery() {
    ColorSensor sensor;
    initialize(sensor);
    ColorReading reading;
    expectReading(0xFF, 0x53);
    assertResult(ColorSensorError::Ok, sensor.readRaw(reading));
    TEST_ASSERT_EQUAL_UINT16(21503, reading.clear);
    TEST_ASSERT_TRUE(reading.valid);
    assertExchanges();
    expectReading(0x00, 0x54);
    assertResult(ColorSensorError::Saturated, sensor.readRaw(reading));
    assertEmptyReading(reading);
    assertExchanges();
    expectReading(0xFF, 0x53);
    assertResult(ColorSensorError::Ok, sensor.readRaw(reading));
    assertExchanges();
}

void test_short_transfer_in_status_or_each_word_invalidates_driver() {
    ColorSensor sensor;
    ColorReading reading;
    for (std::size_t index = 0; index < 5; ++index) {
        initialize(sensor);
        expectReading(0xFF, 0x53);
        assertResult(ColorSensorError::Ok, sensor.readRaw(reading));
        assertExchanges();

        expectReading(0xFF, 0x53);
        Wire.expected.resize(index + 1);
        Wire.expected.back().rx.pop_back();
        assertResult(ColorSensorError::ReadFailed, sensor.readRaw(reading));
        assertEmptyReading(reading);
        TEST_ASSERT_FALSE(sensor.isReady());
        assertResult(ColorSensorError::NotInitialized, sensor.readRaw(reading));
        assertExchanges();
    }
}

void test_short_register_pointer_write_stops_transfer() {
    ColorSensor sensor;
    initialize(sensor);
    ColorReading reading{1, 2, 3, 4, true, 5};
    Wire.rejectNextWrite = true;
    Wire.expected = {{{}}};
    assertResult(ColorSensorError::ReadFailed, sensor.readRaw(reading));
    assertEmptyReading(reading);
    assertExchanges();
    initialize(sensor);
}

void test_read_failure_after_full_reported_count_clears_sample_and_requires_reinit() {
    ColorSensor sensor;
    initialize(sensor);
    ColorReading reading;
    test_clock::uptimeMs = 123456;
    expectReading(0xCD, 0x12);
    assertResult(ColorSensorError::Ok, sensor.readRaw(reading));
    TEST_ASSERT_TRUE(reading.valid);
    assertExchanges();

    // Only the last byte is unavailable despite the full count reported.
    expectReading(0xCD, 0x12);
    auto& blueWord = Wire.expected.back();
    blueWord.rx.pop_back();
    blueWord.reportedReadCount = 2;
    assertResult(ColorSensorError::ReadFailed, sensor.readRaw(reading));
    assertEmptyReading(reading);
    TEST_ASSERT_FALSE(sensor.isReady());
    assertResult(ColorSensorError::NotInitialized, sensor.readRaw(reading));
    assertExchanges();

    initialize(sensor);
    expectReading(0xEF, 0x12);
    assertResult(ColorSensorError::Ok, sensor.readRaw(reading));
    TEST_ASSERT_TRUE(reading.valid);
    TEST_ASSERT_EQUAL_HEX16(0x12EF, reading.clear);
    assertExchanges();
}

void test_wait_ready_and_read_raw_waits_without_reinit_and_distinguishes_bus_fault() {
    ColorSensor sensor;
    initialize(sensor);
    TEST_ASSERT_TRUE(sensor.initializedWithoutProbe());

    // 1. Two AVALID=0 polls followed by AVALID=1 succeeds without rewriting ENABLE!
    Wire.expected = {
        {{0x93}, 1, {0x00}},
        {{0x93}, 1, {0x00}},
        {{0x93}, 1, {0x01}},
        {{0x93}, 1, {0x01}},
        {{0xB4}, 2, {0xE8, 0x03}},
        {{0xB6}, 2, {0x34, 0x12}},
        {{0xB8}, 2, {0x78, 0x23}},
        {{0xBA}, 2, {0xBA, 0x34}},
    };
    ColorReading reading{};
    assertResult(ColorSensorError::Ok, sensor.waitReadyAndReadRaw(reading, 10'000u));
    TEST_ASSERT_TRUE(reading.valid);
    TEST_ASSERT_EQUAL_UINT16(1000u, reading.clear);
    TEST_ASSERT_TRUE(sensor.initializedWithoutProbe());
    assertExchanges();

    // 2. Delayed AVALID exceeding maxWaitUs returns ReadFailed WITHOUT clearing initializedWithoutProbe()!
    Wire.expected = {
        {{0x93}, 1, {0x00}},
        {{0x93}, 1, {0x00}},
        {{0x93}, 1, {0x00}},
    };
    assertResult(ColorSensorError::ReadFailed, sensor.waitReadyAndReadRaw(reading, 4'000u));
    TEST_ASSERT_FALSE(reading.valid);
    TEST_ASSERT_TRUE(sensor.initializedWithoutProbe());
    assertExchanges();

    // 3. Subsequent bus NACK during status poll clears initializedWithoutProbe() and begin() recovers!
    Wire.expected = {
        {{0x93}, 1, {}, 2},
    };
    assertResult(ColorSensorError::ReadFailed, sensor.waitReadyAndReadRaw(reading, 4'000u));
    TEST_ASSERT_FALSE(sensor.initializedWithoutProbe());
    assertExchanges();

    initialize(sensor);
    TEST_ASSERT_TRUE(sensor.initializedWithoutProbe());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_read_before_init_clears_output_and_does_not_use_bus);
    RUN_TEST(test_begin_configures_bus_sensor_and_probes_readiness);
    RUN_TEST(test_begin_rejects_wrong_id_absent_device_and_bus_failure);
    RUN_TEST(test_incomplete_id_read_fails_initialization);
    RUN_TEST(test_config_write_failure_invalidates_initialization_and_begin_recovers);
    RUN_TEST(test_adc_enable_write_failure_leaves_sensor_uninitialized_until_begin_succeeds);
    RUN_TEST(test_avalid_low_clears_reading_then_recovers_without_reinit);
    RUN_TEST(test_little_endian_words_and_uptime);
    RUN_TEST(test_clear_clipping_boundary_and_recovery);
    RUN_TEST(test_short_transfer_in_status_or_each_word_invalidates_driver);
    RUN_TEST(test_short_register_pointer_write_stops_transfer);
    RUN_TEST(test_read_failure_after_full_reported_count_clears_sample_and_requires_reinit);
    RUN_TEST(test_wait_ready_and_read_raw_waits_without_reinit_and_distinguishes_bus_fault);
    return UNITY_END();
}
