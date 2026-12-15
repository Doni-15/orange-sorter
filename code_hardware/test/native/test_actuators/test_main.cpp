#include <unity.h>

#include <deque>
#include <limits>

#include "hardware/GateActuator.hpp"
#include "hardware/SortingActuator.hpp"
#include "../../../src/hardware/detail/ServoMotion.hpp"
#include "ESP32Servo.h"

namespace {
struct SmokeSerial {
    std::deque<char> input;

    void begin(uint32_t) {}
    int available() const { return static_cast<int>(input.size()); }
    int read() {
        const char next = input.front();
        input.pop_front();
        return next;
    }

    void send(const char* line) {
        for (; *line; ++line) {
            input.push_back(*line);
        }
        input.push_back('\n');
    }
} Serial;
}

#include "../../hardware/ServoSmoke.hpp"

using orange_sorter::hardware::ActuatorError;
using orange_sorter::hardware::GateActuator;
using orange_sorter::hardware::GateState;
using orange_sorter::hardware::SortingActuator;
using orange_sorter::hardware::detail::s1PulseUs;
using orange_sorter::hardware::detail::s2PulseUs;
using orange_sorter::models::TargetBin;
namespace pwm = test_servo;

namespace {
constexpr uint8_t kGatePin = 23;
constexpr uint8_t kGuidePin = 19;
constexpr uint32_t kIntervalMs = 15;

std::optional<ActuatorError> gateSmokeCommand(GateActuator& gate, const char* command) {
    if (std::strcmp(command, "OPEN") == 0) {
        return gate.commandOpen();
    }
    return std::nullopt;
}

std::optional<ActuatorError> guideSmokeCommand(SortingActuator& guide, const char* command) {
    if (std::strcmp(command, "W3") == 0) {
        return guide.commandBin(TargetBin::W3_Matang);
    }
    return std::nullopt;
}

template <typename Smoke, typename Command>
void sendLine(Smoke& smoke, Command command, const char* line) {
    Serial.send(line);
    while (Serial.available() > 0) {
        smoke.loop(command);
    }
}

void expectError(ActuatorError expected, ActuatorError actual) {
    TEST_ASSERT_EQUAL_INT(static_cast<int>(expected), static_cast<int>(actual));
}

void expectState(GateState expected, const GateActuator& gate) {
    TEST_ASSERT_EQUAL_INT(static_cast<int>(expected), static_cast<int>(gate.state()));
}

void expectPulse(uint8_t pin, int pulseUs) {
    TEST_ASSERT_FALSE(pwm::writes.empty());
    TEST_ASSERT_EQUAL_UINT8(pin, pwm::writes.back().pin);
    TEST_ASSERT_EQUAL_INT(pulseUs, pwm::writes.back().pulseUs);
}

void expectAttach(size_t index, uint8_t pin, int minUs, int maxUs, int channel) {
    TEST_ASSERT_GREATER_THAN_UINT32(index, pwm::attaches.size());
    const auto& attach = pwm::attaches[index];
    TEST_ASSERT_EQUAL_UINT8(pin, attach.pin);
    TEST_ASSERT_EQUAL_INT(50, attach.hertz);
    TEST_ASSERT_EQUAL_INT(minUs, attach.minUs);
    TEST_ASSERT_EQUAL_INT(maxUs, attach.maxUs);
    TEST_ASSERT_EQUAL_INT(channel, pwm::routes[pin].channel);
}

template <typename Actuator>
void move(Actuator& actuator, uint32_t& now, unsigned steps) {
    actuator.tick(now);
    for (unsigned step = 0; step < steps; ++step) {
        now += kIntervalMs;
        actuator.tick(now);
    }
}
}

void setUp() {
    pwm::reset();
    Serial.input.clear();
    test_clock::uptimeMs = 0;
    test_gpio::state = {};
}
void tearDown() { TEST_ASSERT_EQUAL_UINT(0, pwm::rejectedWrites); }

void test_disarmed_commands_and_ticks_do_not_attach_or_write() {
    GateActuator gate;
    SortingActuator guide;
    expectState(GateState::Detached, gate);
    expectError(ActuatorError::NotInitialized, gate.commandOpen());
    expectError(ActuatorError::NotInitialized, gate.commandClose());
    expectError(ActuatorError::NotInitialized, guide.commandBin(TargetBin::W1_Mentah));
    expectError(ActuatorError::NotInitialized, guide.commandStandby());
    gate.tick(0);
    guide.tick(0);
    gate.detach();
    guide.detach();
    TEST_ASSERT_TRUE(pwm::writes.empty());
    TEST_ASSERT_TRUE(pwm::attaches.empty());
}

void test_begin_uses_configured_channels_and_initial_setpoints() {
    GateActuator gate;
    SortingActuator guide;
    expectError(ActuatorError::Ok, gate.begin());
    expectAttach(0, kGatePin, 500, 1500, 0);
    expectPulse(kGatePin, 500);
    expectState(GateState::Closed, gate);
    TEST_ASSERT_FALSE(gate.isMoving());
    expectError(ActuatorError::Ok, guide.begin());
    expectAttach(1, kGuidePin, 1078, 1922, 1);
    expectPulse(kGuidePin, 1500);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, guide.currentAngleDeg());
    TEST_ASSERT_FALSE(guide.isMoving());
    TEST_ASSERT_EQUAL_UINT(2, pwm::writes.size());
}

void test_hardware_attach_failure_neither_writes_nor_initializes() {
    GateActuator gate;
    SortingActuator guide;
    pwm::nextAttach = pwm::AttachResult::Rejected;
    expectError(ActuatorError::HardwareFault, gate.begin());
    expectState(GateState::Fault, gate);
    expectError(ActuatorError::HardwareFault, gate.commandOpen());
    pwm::nextAttach = pwm::AttachResult::NoLibraryAttach;
    expectError(ActuatorError::HardwareFault, guide.begin());
    expectError(ActuatorError::HardwareFault, guide.commandStandby());
    TEST_ASSERT_TRUE(pwm::writes.empty());
    TEST_ASSERT_FALSE(gate.isMoving());
    TEST_ASSERT_FALSE(guide.isMoving());
    expectError(ActuatorError::Ok, guide.begin());
    expectAttach(2, kGuidePin, 1078, 1922, 0);
}

void test_attach_without_ledc_route_releases_only_its_own_claim() {
    GateActuator gate;
    SortingActuator guide;
    expectError(ActuatorError::Ok, guide.begin());
    pwm::nextAttach = pwm::AttachResult::NoRoute;
    expectError(ActuatorError::HardwareFault, gate.begin());
    expectState(GateState::Fault, gate);
    TEST_ASSERT_EQUAL_UINT(1, pwm::writes.size());
    TEST_ASSERT_EQUAL_UINT(1, pwm::detaches.size());
    TEST_ASSERT_EQUAL_UINT8(kGatePin, pwm::detaches.front());
    TEST_ASSERT_EQUAL_INT(0, pwm::routes[kGuidePin].channel);
    TEST_ASSERT_NULL(pwmFactory(kGatePin));
    expectError(ActuatorError::Ok, gate.begin());
    expectAttach(2, kGatePin, 500, 1500, 1);
}

void test_attach_rejects_wrong_ledc_channel() {
    SortingActuator guide;
    pwm::nextAttach = pwm::AttachResult::MismatchedRoute;
    expectError(ActuatorError::HardwareFault, guide.begin());
    TEST_ASSERT_EQUAL_INT(-1, pwm::routes[kGuidePin].channel);
    TEST_ASSERT_NULL(pwmFactory(kGuidePin));
    TEST_ASSERT_TRUE(pwm::writes.empty());
}

void test_occupied_pwm_pin_is_left_untouched() {
    GateActuator gate;
    pwm::routes[kGatePin].channel = 3;
    expectError(ActuatorError::HardwareFault, gate.begin());
    gate.detach();
    TEST_ASSERT_TRUE(pwm::attaches.empty());
    TEST_ASSERT_TRUE(pwm::detaches.empty());
    TEST_ASSERT_EQUAL_INT(3, pwm::routes[kGatePin].channel);
}

void test_lost_route_stops_motion_without_advancing_the_setpoint() {
    GateActuator gate;
    SortingActuator guide;
    expectError(ActuatorError::Ok, gate.begin());
    expectError(ActuatorError::Ok, guide.begin());
    expectError(ActuatorError::Ok, gate.commandOpen());
    expectError(ActuatorError::Ok, guide.commandBin(TargetBin::W1_Mentah));
    gate.tick(0);
    guide.tick(0);
    pwm::routes[kGatePin] = {};
    pwm::routes[kGuidePin] = {};
    gate.tick(15);
    guide.tick(15);
    expectState(GateState::Fault, gate);
    expectError(ActuatorError::HardwareFault, guide.commandStandby());
    TEST_ASSERT_FALSE(gate.isMoving());
    TEST_ASSERT_FALSE(guide.isMoving());
    TEST_ASSERT_EQUAL_FLOAT(0.0f, gate.currentAngleDeg());
    TEST_ASSERT_EQUAL_FLOAT(0.0f, guide.currentAngleDeg());
    TEST_ASSERT_EQUAL_UINT(2, pwm::writes.size());
    expectError(ActuatorError::Ok, gate.begin());
    expectPulse(kGatePin, 500);
}

void test_detach_while_moving_keeps_other_actuator_operable() {
    GateActuator gate;
    SortingActuator guide;
    expectError(ActuatorError::Ok, gate.begin());
    expectError(ActuatorError::Ok, guide.begin());
    expectError(ActuatorError::Ok, gate.commandOpen());
    expectError(ActuatorError::Ok, guide.commandBin(TargetBin::W3_Matang));
    uint32_t now = 0;
    move(gate, now, 1);
    guide.tick(0);
    gate.detach();
    expectState(GateState::Detached, gate);
    TEST_ASSERT_FALSE(gate.isMoving());
    TEST_ASSERT_EQUAL_FLOAT(2.0f, gate.currentAngleDeg());
    TEST_ASSERT_EQUAL_INT(-1, pwm::routes[kGatePin].channel);
    TEST_ASSERT_EQUAL_INT(1, pwm::routes[kGuidePin].channel);
    gate.tick(now + 15);
    guide.tick(now);
    expectPulse(kGuidePin, 1522);
    TEST_ASSERT_EQUAL_UINT(4, pwm::writes.size());
    expectError(ActuatorError::NotInitialized, gate.commandClose());
    expectError(ActuatorError::Ok, gate.begin());
    expectPulse(kGatePin, 500);
}

void test_idle_detach_is_idempotent_and_failed_release_can_be_retried() {
    GateActuator gate;
    expectError(ActuatorError::Ok, gate.begin());
    pwm::failNextDetach = true;
    gate.detach();
    expectState(GateState::Fault, gate);
    expectError(ActuatorError::HardwareFault, gate.commandOpen());
    gate.detach();
    gate.detach();
    expectState(GateState::Detached, gate);
    TEST_ASSERT_EQUAL_INT(-1, pwm::routes[kGatePin].channel);
    TEST_ASSERT_EQUAL_UINT(1, pwm::detaches.size());
    expectError(ActuatorError::NotInitialized, gate.commandOpen());
    expectError(ActuatorError::Ok, gate.begin());
}

void test_failed_gate_detach_does_not_allow_guide_to_reuse_its_live_channel() {
    GateActuator gate;
    SortingActuator guide;
    expectError(ActuatorError::Ok, gate.begin());
    pwm::failNextDetach = true;
    gate.detach();
    expectState(GateState::Fault, gate);
    TEST_ASSERT_EQUAL_INT(0, pwm::routes[kGatePin].channel);
    expectError(ActuatorError::HardwareFault, guide.begin());
    TEST_ASSERT_EQUAL_UINT(1, pwm::attaches.size());
    TEST_ASSERT_EQUAL_INT(-1, pwm::routes[kGuidePin].channel);
    TEST_ASSERT_EQUAL_INT(500, pwm::pulseOn(kGatePin));
    gate.detach();
    expectError(ActuatorError::Ok, guide.begin());
    expectPulse(kGuidePin, 1500);
}

void test_sorting_detach_cancels_idle_or_active_command() {
    SortingActuator guide;
    expectError(ActuatorError::Ok, guide.begin());
    guide.detach();
    expectError(ActuatorError::NotInitialized, guide.commandStandby());
    expectError(ActuatorError::Ok, guide.begin());
    expectError(ActuatorError::Ok, guide.commandBin(TargetBin::W1_Mentah));
    uint32_t now = 0;
    move(guide, now, 1);
    guide.detach();
    guide.tick(1000);
    TEST_ASSERT_FALSE(guide.isMoving());
    TEST_ASSERT_EQUAL_FLOAT(-2.0f, guide.currentAngleDeg());
    TEST_ASSERT_EQUAL_UINT(3, pwm::writes.size());
    expectError(ActuatorError::Ok, guide.begin());
    expectPulse(kGuidePin, 1500);
}

void test_gate_reaches_both_endpoints_without_overshoot() {
    GateActuator gate;
    expectError(ActuatorError::Ok, gate.begin());
    expectError(ActuatorError::Ok, gate.commandOpen());
    expectState(GateState::Opening, gate);
    uint32_t now = 100;
    move(gate, now, 45);
    expectPulse(kGatePin, 1500);
    TEST_ASSERT_EQUAL_FLOAT(90.0f, gate.currentAngleDeg());
    expectState(GateState::Open, gate);
    TEST_ASSERT_FALSE(gate.isMoving());
    expectError(ActuatorError::Ok, gate.commandClose());
    expectState(GateState::Closing, gate);
    move(gate, now, 45);
    expectPulse(kGatePin, 500);
    expectState(GateState::Closed, gate);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, gate.currentAngleDeg());
    gate.tick(now + 100);
    TEST_ASSERT_EQUAL_UINT(91, pwm::writes.size());
}

void test_sorting_bins_and_standby_snap_to_exact_targets() {
    SortingActuator guide;
    expectError(ActuatorError::Ok, guide.begin());
    uint32_t now = 500;
    expectError(ActuatorError::Ok, guide.commandBin(TargetBin::W1_Mentah));
    move(guide, now, 17);
    TEST_ASSERT_EQUAL_FLOAT(-34.0f, guide.currentAngleDeg());
    TEST_ASSERT_TRUE(guide.isMoving());
    now += kIntervalMs;
    guide.tick(now);
    expectPulse(kGuidePin, 1111);
    TEST_ASSERT_EQUAL_FLOAT(-35.0f, guide.currentAngleDeg());
    TEST_ASSERT_FALSE(guide.isMoving());
    expectError(ActuatorError::Ok, guide.commandBin(TargetBin::W3_Matang));
    move(guide, now, 35);
    expectPulse(kGuidePin, 1889);
    TEST_ASSERT_EQUAL_FLOAT(35.0f, guide.currentAngleDeg());
    expectError(ActuatorError::Ok, guide.commandBin(TargetBin::W2_SetengahMatang));
    move(guide, now, 18);
    expectPulse(kGuidePin, 1500);
    expectError(ActuatorError::Ok, guide.commandBin(TargetBin::W3_Matang));
    move(guide, now, 18);
    expectError(ActuatorError::Ok, guide.commandStandby());
    move(guide, now, 18);
    expectPulse(kGuidePin, 1500);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, guide.currentAngleDeg());
    TEST_ASSERT_FALSE(guide.isMoving());
}

void test_invalid_bin_cannot_change_current_or_pending_motion() {
    SortingActuator guide;
    const auto unknown = static_cast<TargetBin>(77);
    expectError(ActuatorError::AngleOutOfBounds, guide.commandBin(TargetBin::None));
    expectError(ActuatorError::AngleOutOfBounds, guide.commandBin(unknown));
    expectError(ActuatorError::Ok, guide.begin());
    expectError(ActuatorError::AngleOutOfBounds, guide.commandBin(TargetBin::None));
    expectError(ActuatorError::Ok, guide.commandBin(TargetBin::W3_Matang));
    expectError(ActuatorError::AngleOutOfBounds, guide.commandBin(unknown));
    expectError(ActuatorError::AngleOutOfBounds, guide.commandBin(TargetBin::None));
    TEST_ASSERT_EQUAL_UINT(1, pwm::writes.size());
    uint32_t now = 0;
    move(guide, now, 18);
    expectPulse(kGuidePin, 1889);
}

void test_gate_close_can_reverse_opening_but_open_cannot_interrupt_close() {
    GateActuator gate;
    expectError(ActuatorError::Ok, gate.begin());
    expectError(ActuatorError::Ok, gate.commandOpen());
    uint32_t now = 100;
    move(gate, now, 2);
    expectPulse(kGatePin, 544);
    expectError(ActuatorError::Ok, gate.commandClose());
    expectError(ActuatorError::Busy, gate.commandOpen());
    gate.tick(now + 14);
    TEST_ASSERT_EQUAL_FLOAT(4.0f, gate.currentAngleDeg());
    gate.tick(now + 15);
    expectPulse(kGatePin, 522);
    gate.tick(now + 30);
    expectPulse(kGatePin, 500);
    expectState(GateState::Closed, gate);
}

void test_repeated_commands_and_begin_preserve_active_schedule() {
    GateActuator gate;
    SortingActuator guide;
    expectError(ActuatorError::Ok, gate.begin());
    expectError(ActuatorError::Ok, guide.begin());
    expectError(ActuatorError::Ok, gate.commandOpen());
    expectError(ActuatorError::Ok, guide.commandBin(TargetBin::W1_Mentah));
    gate.tick(10);
    guide.tick(10);
    expectError(ActuatorError::Ok, gate.commandOpen());
    expectError(ActuatorError::Ok, guide.commandBin(TargetBin::W1_Mentah));
    expectError(ActuatorError::Busy, guide.commandStandby());
    expectError(ActuatorError::Busy, guide.commandBin(TargetBin::W3_Matang));
    expectError(ActuatorError::Ok, gate.begin());
    expectError(ActuatorError::Ok, guide.begin());
    gate.tick(24);
    guide.tick(24);
    TEST_ASSERT_EQUAL_UINT(2, pwm::writes.size());
    TEST_ASSERT_EQUAL_UINT(2, pwm::attaches.size());
    gate.tick(25);
    expectPulse(kGatePin, 522);
    guide.tick(25);
    expectPulse(kGuidePin, 1478);
}

void test_delayed_ticks_do_not_accumulate_slew_steps() {
    GateActuator gate;
    SortingActuator guide;
    expectError(ActuatorError::Ok, gate.begin());
    expectError(ActuatorError::Ok, guide.begin());
    expectError(ActuatorError::Ok, gate.commandOpen());
    expectError(ActuatorError::Ok, guide.commandBin(TargetBin::W1_Mentah));
    gate.tick(100);
    guide.tick(100);
    gate.tick(1000);
    guide.tick(1000);
    gate.tick(1000);
    guide.tick(1014);
    TEST_ASSERT_EQUAL_UINT(4, pwm::writes.size());
    TEST_ASSERT_EQUAL_FLOAT(2.0f, gate.currentAngleDeg());
    TEST_ASSERT_EQUAL_FLOAT(-2.0f, guide.currentAngleDeg());
    gate.tick(1015);
    guide.tick(1015);
    TEST_ASSERT_EQUAL_FLOAT(4.0f, gate.currentAngleDeg());
    TEST_ASSERT_EQUAL_FLOAT(-4.0f, guide.currentAngleDeg());
}

void test_slew_interval_survives_millis_rollover() {
    GateActuator gate;
    SortingActuator guide;
    expectError(ActuatorError::Ok, gate.begin());
    expectError(ActuatorError::Ok, guide.begin());
    expectError(ActuatorError::Ok, gate.commandOpen());
    expectError(ActuatorError::Ok, guide.commandBin(TargetBin::W1_Mentah));
    gate.tick(UINT32_MAX - 7);
    guide.tick(UINT32_MAX - 7);
    gate.tick(6);
    guide.tick(6);
    TEST_ASSERT_EQUAL_UINT(2, pwm::writes.size());
    gate.tick(7);
    guide.tick(7);
    TEST_ASSERT_EQUAL_FLOAT(2.0f, gate.currentAngleDeg());
    TEST_ASSERT_EQUAL_FLOAT(-2.0f, guide.currentAngleDeg());
}

void test_mapping_inverts_both_mounts_about_their_midpoints() {
    TEST_ASSERT_EQUAL_INT(500, s1PulseUs(0.0f, false));
    TEST_ASSERT_EQUAL_INT(750, s1PulseUs(22.5f, false));
    TEST_ASSERT_EQUAL_INT(1250, s1PulseUs(22.5f, true));
    TEST_ASSERT_EQUAL_INT(1500, s1PulseUs(0.0f, true));
    TEST_ASSERT_EQUAL_INT(500, s1PulseUs(90.0f, true));
    TEST_ASSERT_EQUAL_INT(1111, s2PulseUs(-35.0f, false));
    TEST_ASSERT_EQUAL_INT(1889, s2PulseUs(-35.0f, true));
    TEST_ASSERT_EQUAL_INT(1500, s2PulseUs(0.0f, true));
    TEST_ASSERT_EQUAL_INT(1111, s2PulseUs(35.0f, true));
}

void test_mapping_rejects_out_of_bounds_and_nonfinite_angles() {
    TEST_ASSERT_EQUAL_INT(1500, s1PulseUs(90.0f, false));
    TEST_ASSERT_EQUAL_INT(1078, s2PulseUs(-38.0f, false));
    TEST_ASSERT_EQUAL_INT(1922, s2PulseUs(38.0f, false));
    TEST_ASSERT_EQUAL_INT(0, s1PulseUs(-0.01f, false));
    TEST_ASSERT_EQUAL_INT(0, s1PulseUs(90.01f, true));
    TEST_ASSERT_EQUAL_INT(0, s2PulseUs(-38.01f, false));
    TEST_ASSERT_EQUAL_INT(0, s2PulseUs(38.01f, true));
    TEST_ASSERT_EQUAL_INT(0, s1PulseUs(std::numeric_limits<float>::quiet_NaN(), false));
    TEST_ASSERT_EQUAL_INT(0, s2PulseUs(std::numeric_limits<float>::infinity(), false));
}

void test_smoke_setup_and_malformed_arm_commands_leave_gpio_disarmed() {
    using namespace orange_sorter::hardware::detail;
    orange_sorter::smoke::ServoSmoke<GateActuator> smoke(
        "TEST6", kGatePin, 0.0f, kS1PulseRange, "ANG ",
        [](float angle) { return s1PulseUs(angle); });
    smoke.setup("");
    sendLine(smoke, gateSmokeCommand, "OPEN");
    sendLine(smoke, gateSmokeCommand, "ARM 0 EXTRA");
    sendLine(smoke, gateSmokeCommand, "CAL ARM 0 EXTRA");
    sendLine(smoke, gateSmokeCommand, "ARM 0                                          X");
    TEST_ASSERT_EQUAL_UINT8(INPUT, test_gpio::state.modes[kGatePin]);
    TEST_ASSERT_TRUE(pwm::attaches.empty());
    TEST_ASSERT_TRUE(pwm::writes.empty());
}

void test_smoke_driver_and_manual_modes_require_detach_between_them() {
    using namespace orange_sorter::hardware::detail;
    orange_sorter::smoke::ServoSmoke<GateActuator> smoke(
        "TEST6", kGatePin, 0.0f, kS1PulseRange, "ANG ",
        [](float angle) { return s1PulseUs(angle); });
    smoke.setup("");
    sendLine(smoke, gateSmokeCommand, "ARM 0");
    sendLine(smoke, gateSmokeCommand, "CAL ARM 0");
    sendLine(smoke, gateSmokeCommand, "ANG 0.5");
    TEST_ASSERT_EQUAL_UINT(1, pwm::attaches.size());
    TEST_ASSERT_EQUAL_UINT(1, pwm::writes.size());
    sendLine(smoke, gateSmokeCommand, "OPEN");
    test_clock::uptimeMs += 15;
    smoke.loop(gateSmokeCommand);
    expectPulse(kGatePin, 522);
    sendLine(smoke, gateSmokeCommand, "STOP");
    TEST_ASSERT_EQUAL_INT(-1, pwm::routes[kGatePin].channel);
    sendLine(smoke, gateSmokeCommand, "CAL ARM 0");
    expectPulse(kGatePin, 500);
    sendLine(smoke, gateSmokeCommand, "ANG 0.5");
    test_clock::uptimeMs += 15;
    smoke.loop(gateSmokeCommand);
    expectPulse(kGatePin, 506);
    sendLine(smoke, gateSmokeCommand, "DETACH");
}

void test_manual_smoke_rejects_invalid_angles_and_slews_to_valid_angle() {
    using namespace orange_sorter::hardware::detail;
    orange_sorter::smoke::ServoSmoke<SortingActuator> smoke(
        "TEST7", kGuidePin, 0.0f, s2PulseRange(), "MECH ",
        [](float angle) { return s2PulseUs(angle); });
    smoke.setup("");
    pwm::nextAttach = pwm::AttachResult::NoRoute;
    sendLine(smoke, guideSmokeCommand, "CAL ARM 0");
    TEST_ASSERT_TRUE(pwm::writes.empty());
    sendLine(smoke, guideSmokeCommand, "CAL ARM 0");
    sendLine(smoke, guideSmokeCommand, "MECH 38.01");
    sendLine(smoke, guideSmokeCommand, "MECH NAN");
    sendLine(smoke, guideSmokeCommand, "MECH INF");
    sendLine(smoke, guideSmokeCommand, "MECH -3TRA");
    test_clock::uptimeMs += 100;
    smoke.loop(guideSmokeCommand);
    TEST_ASSERT_EQUAL_UINT(1, pwm::writes.size());
    sendLine(smoke, guideSmokeCommand, "MECH -3");
    test_clock::uptimeMs += 15;
    smoke.loop(guideSmokeCommand);
    expectPulse(kGuidePin, 1478);
    test_clock::uptimeMs += 15;
    smoke.loop(guideSmokeCommand);
    expectPulse(kGuidePin, 1467);
    sendLine(smoke, guideSmokeCommand, "DETACH");
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_disarmed_commands_and_ticks_do_not_attach_or_write);
    RUN_TEST(test_begin_uses_configured_channels_and_initial_setpoints);
    RUN_TEST(test_hardware_attach_failure_neither_writes_nor_initializes);
    RUN_TEST(test_attach_without_ledc_route_releases_only_its_own_claim);
    RUN_TEST(test_attach_rejects_wrong_ledc_channel);
    RUN_TEST(test_occupied_pwm_pin_is_left_untouched);
    RUN_TEST(test_lost_route_stops_motion_without_advancing_the_setpoint);
    RUN_TEST(test_detach_while_moving_keeps_other_actuator_operable);
    RUN_TEST(test_idle_detach_is_idempotent_and_failed_release_can_be_retried);
    RUN_TEST(test_failed_gate_detach_does_not_allow_guide_to_reuse_its_live_channel);
    RUN_TEST(test_sorting_detach_cancels_idle_or_active_command);
    RUN_TEST(test_gate_reaches_both_endpoints_without_overshoot);
    RUN_TEST(test_sorting_bins_and_standby_snap_to_exact_targets);
    RUN_TEST(test_invalid_bin_cannot_change_current_or_pending_motion);
    RUN_TEST(test_gate_close_can_reverse_opening_but_open_cannot_interrupt_close);
    RUN_TEST(test_repeated_commands_and_begin_preserve_active_schedule);
    RUN_TEST(test_delayed_ticks_do_not_accumulate_slew_steps);
    RUN_TEST(test_slew_interval_survives_millis_rollover);
    RUN_TEST(test_mapping_inverts_both_mounts_about_their_midpoints);
    RUN_TEST(test_mapping_rejects_out_of_bounds_and_nonfinite_angles);
    RUN_TEST(test_smoke_setup_and_malformed_arm_commands_leave_gpio_disarmed);
    RUN_TEST(test_smoke_driver_and_manual_modes_require_detach_between_them);
    RUN_TEST(test_manual_smoke_rejects_invalid_angles_and_slews_to_valid_angle);
    return UNITY_END();
}
