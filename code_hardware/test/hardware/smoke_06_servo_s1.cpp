#include "ServoSmoke.hpp"
#include "config/Pins.hpp"

namespace {
using orange_sorter::config::HardwareConfig;
using orange_sorter::config::Pins;
using orange_sorter::hardware::ActuatorError;
using orange_sorter::hardware::GateActuator;
namespace pwm = orange_sorter::hardware::detail;

orange_sorter::smoke::ServoSmoke<GateActuator> smoke(
    "SMOKE6", Pins::kServoGateS1Pwm, HardwareConfig::kServoS1MinAngleDeg,
    pwm::kS1PulseRange, "ANG ", [](float angleDeg) { return pwm::s1PulseUs(angleDeg); });

std::optional<ActuatorError> command(GateActuator& gate, const char* text) {
    if (std::strcmp(text, "OPEN") == 0 || std::strcmp(text, "90") == 0) {
        return gate.commandOpen();
    }
    if (std::strcmp(text, "CLOSE") == 0 || std::strcmp(text, "0") == 0) {
        return gate.commandClose();
    }
    return std::nullopt;
}
}

void setup() {
    smoke.setup("ARM 0 | CLOSE | OPEN | DETACH | CAL ARM 0 then ANG <deg>");
}

void loop() {
    smoke.loop(command);
}
