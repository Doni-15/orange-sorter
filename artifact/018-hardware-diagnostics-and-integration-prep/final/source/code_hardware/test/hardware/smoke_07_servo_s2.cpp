#include "ServoSmoke.hpp"
#include "config/Pins.hpp"
#include "hardware/SortingActuator.hpp"

namespace {
using orange_sorter::config::HardwareConfig;
using orange_sorter::config::Pins;
using orange_sorter::hardware::ActuatorError;
using orange_sorter::hardware::SortingActuator;
using orange_sorter::models::TargetBin;
namespace pwm = orange_sorter::hardware::detail;

orange_sorter::smoke::ServoSmoke<SortingActuator> smoke(
    "SMOKE7", Pins::kServoGuideS2Pwm, HardwareConfig::kServoS2ProvisionalW2Deg,
    pwm::s2PulseRange(), "MECH ", [](float angleDeg) { return pwm::s2PulseUs(angleDeg); });

std::optional<ActuatorError> command(SortingActuator& guide, const char* text) {
    if (std::strcmp(text, "W1") == 0) {
        return guide.commandBin(TargetBin::W1_Mentah);
    }
    if (std::strcmp(text, "W2") == 0) {
        return guide.commandStandby();
    }
    if (std::strcmp(text, "W3") == 0) {
        return guide.commandBin(TargetBin::W3_Matang);
    }
    return std::nullopt;
}
}

void setup() {
    smoke.setup("ARM 0 | W1 | W2 | W3 | DETACH | CAL ARM 0 then MECH <deg>");
}

void loop() {
    smoke.loop(command);
}
