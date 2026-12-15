#include <unity.h>

#include <Arduino.h>
#include <vector>

#include "hardware/SizeSensor.hpp"

using orange_sorter::hardware::SizeSensor;
using orange_sorter::hardware::SizeSensorError;
using test_gpio::Operation;
using test_gpio::state;

namespace {
constexpr uint8_t kExpectedTrig = 5;
constexpr uint8_t kExpectedEcho = 18;
constexpr uint32_t kExpectedBudgetUs = 30000u;
constexpr uint32_t kExpectedTriggerUs = 12u;

void assertResult(SizeSensorError expected, SizeSensorError actual) {
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(expected), static_cast<uint8_t>(actual));
}

void assertCall(std::size_t index, Operation operation, uint8_t pin, uint8_t value,
                uint32_t atUs, unsigned long timeoutUs = 0) {
    const auto& call = state.calls.at(index);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(operation), static_cast<uint8_t>(call.operation));
    TEST_ASSERT_EQUAL_UINT8(pin, call.pin);
    TEST_ASSERT_EQUAL_UINT8(value, call.value);
    TEST_ASSERT_EQUAL_UINT32(atUs, call.atUs);
    TEST_ASSERT_EQUAL_UINT32(timeoutUs, call.timeoutUs);
}

void assertTimeout(SizeSensor& sensor, float& distanceMm) {
    const uint32_t startedAtUs = test_clock::waitedUs;
    assertResult(SizeSensorError::EchoTimeout, sensor.readDistanceMm(distanceMm));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, distanceMm);
    TEST_ASSERT_EQUAL_UINT8(LOW, state.levels[kExpectedTrig]);
    TEST_ASSERT_EQUAL_UINT32(kExpectedBudgetUs + kExpectedTriggerUs,
                             test_clock::waitedUs - startedAtUs);
}
}  // namespace

void setUp() {
    state = {};
    test_clock::waitedUs = 0;
}

void tearDown() {}

void test_read_before_begin_clears_output_without_touching_gpio() {
    SizeSensor sensor;
    float distanceMm = 90.0f;
    assertResult(SizeSensorError::NotInitialized, sensor.readDistanceMm(distanceMm));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, distanceMm);
    TEST_ASSERT_TRUE(state.calls.empty());
}

void test_begin_configures_locked_pins_with_trig_idle_low() {
    SizeSensor sensor;
    state.levels[kExpectedTrig] = HIGH;
    assertResult(SizeSensorError::Ok, sensor.begin());
    TEST_ASSERT_EQUAL_UINT(3, state.calls.size());
    assertCall(0, Operation::Mode, kExpectedTrig, OUTPUT, 0);
    assertCall(1, Operation::Write, kExpectedTrig, LOW, 0);
    assertCall(2, Operation::Mode, kExpectedEcho, INPUT, 0);
    TEST_ASSERT_EQUAL_UINT8(LOW, state.levels[kExpectedTrig]);
}

void test_read_generates_one_trigger_and_converts_echo_to_mm() {
    SizeSensor sensor;
    assertResult(SizeSensorError::Ok, sensor.begin());
    state.calls.clear();
    state.echo = {20u, 200u, 1000u};
    float distanceMm = 0.0f;

    assertResult(SizeSensorError::Ok, sensor.readDistanceMm(distanceMm));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 171.5f, distanceMm);
    TEST_ASSERT_EQUAL_UINT(4, state.calls.size());
    assertCall(0, Operation::Write, kExpectedTrig, LOW, 0);
    assertCall(1, Operation::Write, kExpectedTrig, HIGH, 2);
    assertCall(2, Operation::Write, kExpectedTrig, LOW, 12);
    assertCall(3, Operation::PulseIn, kExpectedEcho, HIGH, 12, kExpectedBudgetUs);
    TEST_ASSERT_EQUAL_UINT8(LOW, state.levels[kExpectedTrig]);
    TEST_ASSERT_EQUAL_UINT32(1232, test_clock::waitedUs);
}

void test_echo_held_low_times_out() {
    SizeSensor sensor;
    assertResult(SizeSensorError::Ok, sensor.begin());
    float distanceMm = 90.0f;
    assertTimeout(sensor, distanceMm);
}

void test_echo_already_high_and_never_cleared_times_out() {
    SizeSensor sensor;
    assertResult(SizeSensorError::Ok, sensor.begin());
    state.echo.previousHighUs = std::nullopt;
    float distanceMm = 90.0f;
    assertTimeout(sensor, distanceMm);
}

void test_echo_rises_without_falling_times_out() {
    SizeSensor sensor;
    assertResult(SizeSensorError::Ok, sensor.begin());
    state.echo.waitForRiseUs = 500u;
    float distanceMm = 90.0f;
    assertTimeout(sensor, distanceMm);
}

void test_echo_phases_share_one_timeout_budget() {
    SizeSensor sensor;
    assertResult(SizeSensorError::Ok, sensor.begin());
    state.echo = {4000u, 20000u, 10000u};
    float distanceMm = 90.0f;
    assertTimeout(sensor, distanceMm);
}

void test_dead_zone_boundary_clears_invalid_distance() {
    SizeSensor sensor;
    assertResult(SizeSensorError::Ok, sensor.begin());
    state.echo = {0u, 10u, 116u};
    float distanceMm = 90.0f;
    assertResult(SizeSensorError::BelowDeadZone, sensor.readDistanceMm(distanceMm));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, distanceMm);
    TEST_ASSERT_EQUAL_UINT8(LOW, state.levels[kExpectedTrig]);

    state.echo.pulseWidthUs = 117u;
    assertResult(SizeSensorError::Ok, sensor.readDistanceMm(distanceMm));
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 20.0655f, distanceMm);
}

void test_duration_above_budget_is_rejected_and_exact_limit_is_inclusive() {
    SizeSensor sensor;
    assertResult(SizeSensorError::Ok, sensor.begin());
    state.echo = {0u, 0u, 30000u};
    float distanceMm = 0.0f;
    assertResult(SizeSensorError::Ok, sensor.readDistanceMm(distanceMm));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 5145.0f, distanceMm);

    state.forcedPulseUs = 30001ul;
    assertResult(SizeSensorError::OutOfRange, sensor.readDistanceMm(distanceMm));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, distanceMm);
    TEST_ASSERT_EQUAL_UINT8(LOW, state.levels[kExpectedTrig]);
}

void test_timeout_drops_previous_sample_and_next_ping_recovers_without_begin() {
    SizeSensor sensor;
    assertResult(SizeSensorError::Ok, sensor.begin());
    state.echo = {0u, 100u, 1000u};
    float distanceMm = 0.0f;
    assertResult(SizeSensorError::Ok, sensor.readDistanceMm(distanceMm));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 171.5f, distanceMm);

    state.echo = {};
    assertTimeout(sensor, distanceMm);

    state.echo = {0u, 100u, 600u};
    assertResult(SizeSensorError::Ok, sensor.readDistanceMm(distanceMm));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 102.9f, distanceMm);
    TEST_ASSERT_EQUAL_UINT8(LOW, state.levels[kExpectedTrig]);
}

void test_guarded_read_enforces_61ms_spacing_across_burst_timeout_and_rollover() {
    test_clock::virtualTime = true;
    test_clock::nowUs = 1000u;
    test_clock::waitedUs = 0u;
    SizeSensor sensor;
    assertResult(SizeSensorError::Ok, sensor.begin());
    state.calls.clear();

    // 1. Back-to-back guarded calls enforce >= 61,000 us between completion and next trigger
    state.echo = {0u, 100u, 700u};
    float mm = 0.0f;
    assertResult(SizeSensorError::Ok, sensor.readDistanceMmGuarded(mm));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 120.05f, mm);
    assertResult(SizeSensorError::Ok, sensor.readDistanceMmGuarded(mm));

    // 2. Timeout followed immediately by guarded read also enforces >= 61,000 us
    state.echo = {};
    assertResult(SizeSensorError::EchoTimeout, sensor.readDistanceMmGuarded(mm));
    state.echo = {0u, 100u, 700u};
    assertResult(SizeSensorError::Ok, sensor.readDistanceMmGuarded(mm));

    std::vector<uint32_t> trigHighAt;
    for (const auto& call : state.calls) {
        if (call.operation == Operation::Write && call.pin == kExpectedTrig && call.value == HIGH) {
            trigHighAt.push_back(call.atUs);
        }
    }
    TEST_ASSERT_EQUAL_UINT(4u, trigHighAt.size());
    for (std::size_t i = 1u; i < trigHighAt.size(); ++i) {
        TEST_ASSERT_GREATER_OR_EQUAL_UINT32(61'000u, trigHighAt[i] - trigHighAt[i - 1u]);
    }

    // 3. Rollover across UINT32_MAX preserves >= 61,000 us guard!
    state.calls.clear();
    test_clock::nowUs = UINT32_MAX - 10'000u;
    sensor.noteExternalPingCompleted();
    const uint32_t markUs = micros();
    assertResult(SizeSensorError::Ok, sensor.readDistanceMmGuarded(mm));
    uint32_t firstTrigAfterWrap = 0u;
    for (const auto& call : state.calls) {
        if (call.operation == Operation::Write && call.pin == kExpectedTrig && call.value == HIGH) {
            firstTrigAfterWrap = call.atUs;
            break;
        }
    }
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(61'000u, static_cast<uint32_t>(firstTrigAfterWrap - markUs));
    test_clock::virtualTime = false;
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_read_before_begin_clears_output_without_touching_gpio);
    RUN_TEST(test_begin_configures_locked_pins_with_trig_idle_low);
    RUN_TEST(test_read_generates_one_trigger_and_converts_echo_to_mm);
    RUN_TEST(test_echo_held_low_times_out);
    RUN_TEST(test_echo_already_high_and_never_cleared_times_out);
    RUN_TEST(test_echo_rises_without_falling_times_out);
    RUN_TEST(test_echo_phases_share_one_timeout_budget);
    RUN_TEST(test_dead_zone_boundary_clears_invalid_distance);
    RUN_TEST(test_duration_above_budget_is_rejected_and_exact_limit_is_inclusive);
    RUN_TEST(test_timeout_drops_previous_sample_and_next_ping_recovers_without_begin);
    RUN_TEST(test_guarded_read_enforces_61ms_spacing_across_burst_timeout_and_rollover);
    return UNITY_END();
}
