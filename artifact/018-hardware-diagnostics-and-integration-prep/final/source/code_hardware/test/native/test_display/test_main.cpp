#include <unity.h>

#include <Adafruit_SSD1306.h>
#include <Wire.h>

#include <array>
#include <cstring>
#include <limits>

#include "hardware/ColorSensor.hpp"
#include "hardware/Display.hpp"

using namespace orange_sorter::hardware;
using namespace orange_sorter::models;

namespace {
constexpr uint8_t kOledAddress = 0x3C;
using test_oled::state;

void expectProbe(uint8_t status = 0) {
    TwoWire::Exchange exchange;
    exchange.address = kOledAddress;
    exchange.status = status;
    Wire.expected.push_back(exchange);
}

void assertResult(DisplayError expected, DisplayError actual) {
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(expected), static_cast<uint8_t>(actual));
}

void assertBus() {
    TEST_ASSERT_TRUE(Wire.expected.empty());
    TEST_ASSERT_TRUE(Wire.matched);
}

void initialize(Display& display) {
    expectProbe();
    assertResult(DisplayError::Ok, display.begin());
    assertBus();
}

void assertRow(std::size_t row, const char* text) {
    TEST_ASSERT_TRUE(row < state.visible.size());
    TEST_ASSERT_EQUAL_INT(0, state.visible[row].x);
    TEST_ASSERT_EQUAL_INT(8 * row, state.visible[row].y);
    TEST_ASSERT_EQUAL_STRING(text, state.visible[row].value.c_str());
}

SortingRecord fixtureRecord() {
    SortingRecord record;
    record.measurement.color = {65535, 65535, 65535, 600, true, 0};
    record.measurement.size.estimatedDiameterMm = 70.5f;
    record.measurement.size.valid = true;
    record.measurement.complete = true;
    record.classification = {MaturityCategory::Matang, SizeCategory::Kecil, TargetBin::W3_Matang,
                             BusinessGrade::Ekonomis, true, "fixture"};
    record.servoS2AngleDeg = 35.0f;
    record.gateReleased = true;
    return record;
}
}  // namespace

void setUp() {
    Wire = {};
    test_oled::state = {};
}

void tearDown() {}

void test_render_before_init_has_no_bus_or_frame_effect() {
    Display display;
    assertResult(DisplayError::NotInitialized, display.showStatus("READY", "", true));
    assertResult(DisplayError::NotInitialized, display.showSortingSummary({}, {}, false));
    TEST_ASSERT_EQUAL_UINT(0, state.flushes);
    TEST_ASSERT_EQUAL_UINT(0, Wire.beginCalls);
    assertBus();
}

void test_init_uses_locked_bus_device_and_clock_without_library_reinit() {
    Display display;
    initialize(display);
    TEST_ASSERT_EQUAL_UINT(1, Wire.beginCalls);
    TEST_ASSERT_EQUAL_INT(21, Wire.sda);
    TEST_ASSERT_EQUAL_INT(22, Wire.scl);
    TEST_ASSERT_EQUAL_UINT8(0x3C, state.address);
    TEST_ASSERT_EQUAL_UINT8(SSD1306_SWITCHCAPVCC, state.vccMode);
    TEST_ASSERT_EQUAL_UINT8(128, state.width);
    TEST_ASSERT_EQUAL_UINT8(64, state.height);
    TEST_ASSERT_EQUAL_INT(-1, state.resetPin);
    TEST_ASSERT_EQUAL_UINT(1, state.flushes);
    TEST_ASSERT_FALSE(state.wrap);
    TEST_ASSERT_EQUAL_UINT32(100000, Wire.clockHz);
    TEST_ASSERT_FALSE(Wire.clockChangesHz.empty());
    for (const auto hz : Wire.clockChangesHz) {
        TEST_ASSERT_EQUAL_UINT32(100000, hz);
    }
}

void test_init_handles_address_nack_and_bus_errors_before_library_begin() {
    Display display;
    expectProbe(2);
    assertResult(DisplayError::DeviceNotFound, display.begin());
    expectProbe(5);
    assertResult(DisplayError::RenderFailed, display.begin());
    Wire.beginSucceeds = false;
    assertResult(DisplayError::RenderFailed, display.begin());
    assertResult(DisplayError::NotInitialized, display.showStatus("READY", "", true));
    TEST_ASSERT_EQUAL_UINT(0, state.beginCalls);
    TEST_ASSERT_EQUAL_UINT(0, state.flushes);
    assertBus();
}

void test_library_init_failure_blocks_render_until_begin_recovers() {
    Display display;
    state.beginSucceeds = false;
    expectProbe();
    assertResult(DisplayError::RenderFailed, display.begin());
    assertResult(DisplayError::NotInitialized, display.showStatus("READY", "", true));
    TEST_ASSERT_EQUAL_UINT(0, state.flushes);
    state.beginSucceeds = true;
    initialize(display);
    expectProbe();
    assertResult(DisplayError::Ok, display.showStatus("READY", "Recovered", true));
    assertRow(2, "Recovered");
    assertBus();
}

void test_render_probe_failure_preserves_visible_frame_and_requires_begin() {
    Display display;
    initialize(display);
    expectProbe();
    assertResult(DisplayError::Ok, display.showStatus("OLD", "Visible", true));
    expectProbe(2);
    assertResult(DisplayError::RenderFailed, display.showSortingSummary({}, {}, false));
    assertRow(1, "OLD");
    TEST_ASSERT_EQUAL_UINT(2, state.flushes);
    assertResult(DisplayError::NotInitialized, display.showStatus("NEW", "", false));
    initialize(display);
    expectProbe();
    assertResult(DisplayError::Ok, display.showStatus("NEW", "", false));
    assertRow(1, "NEW");
    assertBus();
}

void test_status_connection_flags_null_and_long_text_fit_screen() {
    Display display;
    initialize(display);
    expectProbe();
    assertResult(DisplayError::Ok, display.showStatus(nullptr, nullptr, false));
    assertRow(0, "[OFFLINE]");
    assertRow(1, "-");
    assertRow(2, "-");
    const char* longDetail =
        "abcdefghijklmnopqrstuabcdefghijklmnopqrstuabcdefghijklmnopqrstu"
        "abcdefghijklmnopqrstuabcdefghijklmnopqrstuabcdefghijklmnopqrstu123";
    expectProbe();
    assertResult(DisplayError::Ok, display.showStatus("ABCDEFGHIJKLMNOPQRSTUVWX", longDetail, true));
    assertRow(0, "[ONLINE]");
    assertRow(1, "ABCDEFGHIJKLMNOPQR...");
    assertRow(2, "abcdefghijklmnopqrstu");
    assertRow(7, "abcdefghijklmnopqr...");
    TEST_ASSERT_EQUAL_UINT(8, state.visible.size());
    TEST_ASSERT_TRUE(state.frameFits);
    assertBus();
}

void test_summary_uses_exact_snapshot_values_and_preserves_inputs() {
    Display display;
    initialize(display);
    const auto record = fixtureRecord();
    const SortingCountersSnapshot counters{1, 22, 333, 4444};
    std::array<unsigned char, sizeof(record)> recordBytes{};
    std::array<unsigned char, sizeof(counters)> counterBytes{};
    std::memcpy(recordBytes.data(), &record, recordBytes.size());
    std::memcpy(counterBytes.data(), &counters, counterBytes.size());
    expectProbe();
    assertResult(DisplayError::Ok, display.showSortingSummary(record, counters, false));
    assertRow(0, "[OFFLINE]");
    assertRow(1, "RGB 65535/65535/65535");
    assertRow(2, "D:7.05 cm G:Ekonomis");
    assertRow(3, "C:Matang U:Kecil");
    assertRow(4, "S1:lepas S2:+35.0deg");
    assertRow(5, "W1 W2 / W3 INVALID");
    assertRow(6, "1 22");
    assertRow(7, "333 4444");
    TEST_ASSERT_TRUE(state.frameFits);
    TEST_ASSERT_EQUAL_MEMORY(recordBytes.data(), &record, recordBytes.size());
    TEST_ASSERT_EQUAL_MEMORY(counterBytes.data(), &counters, counterBytes.size());
    assertBus();
}

void test_invalid_fields_are_marked_and_large_counters_fit_without_truncation() {
    Display display;
    initialize(display);
    auto record = fixtureRecord();
    record.measurement.color.valid = false;
    record.measurement.size.valid = false;
    record.classification.valid = false;
    record.servoS2AngleDeg = std::numeric_limits<float>::infinity();
    record.gateReleased = false;
    constexpr uint32_t maximum = std::numeric_limits<uint32_t>::max();
    expectProbe();
    assertResult(DisplayError::Ok, display.showSortingSummary(record, {maximum, maximum, maximum, maximum}, true));
    assertRow(0, "[ONLINE]");
    assertRow(1, "RGB --");
    assertRow(2, "D:-- G:--");
    assertRow(3, "C:-- U:--");
    assertRow(4, "S1:belum S2:--");
    assertRow(6, "4294967295 4294967295");
    assertRow(7, "4294967295 4294967295");
    TEST_ASSERT_TRUE(state.frameFits);
    assertBus();
}

void test_summary_bounds_corrupt_numbers_and_handles_other_categories() {
    Display display;
    initialize(display);
    auto record = fixtureRecord();
    record.measurement.size.estimatedDiameterMm = std::numeric_limits<float>::max();
    record.classification.maturity = MaturityCategory::SetengahMatang;
    record.classification.size = SizeCategory::Sedang;
    record.classification.businessGrade = BusinessGrade::Standar;
    record.servoS2AngleDeg = std::numeric_limits<float>::max();
    expectProbe();
    assertResult(DisplayError::Ok, display.showSortingSummary(record, {}, true));
    assertRow(2, "D:-- G:Standar");
    assertRow(3, "C:Set.Mat U:Sedang");
    assertRow(4, "S1:lepas S2:--");
    TEST_ASSERT_TRUE(state.frameFits);
    assertBus();
}

void test_color_sensor_can_read_after_display_on_shared_wire() {
    ColorSensor colorSensor;
    Wire.expected = {{{}}, {{0x92}, 1, {0x44}}, {{0x80, 0x01}}, {{0x81, 0xEB}},
                     {{0x8F, 0x01}}, {{0x80, 0x03}}};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ColorSensorError::Ok),
                            static_cast<uint8_t>(colorSensor.begin()));
    Display display;
    initialize(display);
    expectProbe();
    assertResult(DisplayError::Ok, display.showStatus("READY", "Shared bus", true));

    Wire.expected = {{{0x93}, 1, {1}}, {{0xB4}, 2, {0x34, 0x12}}, {{0xB6}, 2, {2, 0}},
                     {{0xB8}, 2, {3, 0}}, {{0xBA}, 2, {4, 0}}};
    ColorReading reading;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ColorSensorError::Ok),
                            static_cast<uint8_t>(colorSensor.readRaw(reading)));
    TEST_ASSERT_TRUE(reading.valid);
    TEST_ASSERT_EQUAL_UINT16(0x1234, reading.clear);
    TEST_ASSERT_EQUAL_UINT32(100000, Wire.clockHz);
    assertBus();
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_render_before_init_has_no_bus_or_frame_effect);
    RUN_TEST(test_init_uses_locked_bus_device_and_clock_without_library_reinit);
    RUN_TEST(test_init_handles_address_nack_and_bus_errors_before_library_begin);
    RUN_TEST(test_library_init_failure_blocks_render_until_begin_recovers);
    RUN_TEST(test_render_probe_failure_preserves_visible_frame_and_requires_begin);
    RUN_TEST(test_status_connection_flags_null_and_long_text_fit_screen);
    RUN_TEST(test_summary_uses_exact_snapshot_values_and_preserves_inputs);
    RUN_TEST(test_invalid_fields_are_marked_and_large_counters_fit_without_truncation);
    RUN_TEST(test_summary_bounds_corrupt_numbers_and_handles_other_categories);
    RUN_TEST(test_color_sensor_can_read_after_display_on_shared_wire);
    return UNITY_END();
}
