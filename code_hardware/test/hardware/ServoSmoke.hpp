#pragma once

#include <Arduino.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <optional>

#include "../../src/hardware/detail/ServoMotion.hpp"
#include "hardware/GateActuator.hpp"
#include "utils/Logger.hpp"

namespace orange_sorter::smoke {

namespace pwm = hardware::detail;
using hardware::ActuatorError;

// Keep manual-angle commands confined to the smoke firmware.
template <typename Actuator>
class ServoSmoke {
public:
    using DriverCommand = std::optional<ActuatorError> (*)(Actuator&, const char*);
    using PulseMapping = int (*)(float);

    ServoSmoke(const char* tag, uint8_t pin, float initialDeg, pwm::PulseRange range,
               const char* manualPrefix, PulseMapping mapPulse)
        : tag_(tag), pin_(pin), initialDeg_(initialDeg), range_(range),
          manualPrefix_(manualPrefix), mapPulse_(mapPulse) {}

    void setup(const char* commands) {
        pinMode(pin_, INPUT);
        Serial.begin(config::SystemConfig::kSerialBaudRate);
        OS_LOG_INFO(tag_, "DISARMED on GPIO %u. %s", static_cast<unsigned>(pin_), commands);
        OS_LOG_WARN(tag_, "Before physical ARM: approved bench procedure, validated Rail B and horn removed.");
    }

    void loop(DriverCommand command) {
        pollCommand(command);
        if (!armed_) {
            return;
        }
        const uint32_t nowMs = millis();
        const bool wasMoving = isMoving();
        if (mode_ == Mode::Driver) {
            driver_.tick(nowMs);
        } else if (pwm::pwmIsRouted(manualServo_, pin_, channel_)) {
            tickManual(nowMs);
        }
        if (!armed_) {
            return;
        }
        if (pwm::routedChannel(pin_) != channel_) {
            OS_LOG_ERROR(tag_, "LEDC route lost. Last requested angle %.1f deg.", currentDeg());
            disarm();
        } else if (wasMoving && !isMoving()) {
            OS_LOG_INFO(tag_, "Final commanded angle %.1f deg. Physical position unverified.", currentDeg());
        }
    }

private:
    enum class Mode { Disarmed, Driver, Calibration };

    bool isMoving() const {
        return mode_ == Mode::Driver ? driver_.isMoving() : manualDeg_ != targetDeg_;
    }

    float currentDeg() const {
        return mode_ == Mode::Driver ? driver_.currentAngleDeg() : manualDeg_;
    }

    void pollCommand(DriverCommand command) {
        if (Serial.available() <= 0) {
            return;
        }
        const char ch = static_cast<char>(Serial.read());
        if (ch == '\r' || ch == '\n') {
            if (tooLong_) {
                OS_LOG_WARN(tag_, "Command discarded: line too long.");
            } else if (length_ > 0) {
                line_[length_] = '\0';
                handleCommand(command);
            }
            length_ = 0;
            tooLong_ = false;
        } else if (length_ + 1 < sizeof(line_) && ch >= ' ' && ch <= '~') {
            line_[length_++] = (ch >= 'a' && ch <= 'z') ? ch - 'a' + 'A' : ch;
        } else {
            tooLong_ = true;
        }
    }

    void handleCommand(DriverCommand command) {
        if (std::strcmp(line_, "DETACH") == 0 || std::strcmp(line_, "STOP") == 0) {
            disarm();
        } else if (std::strcmp(line_, "ARM 0") == 0) {
            arm(Mode::Driver);
        } else if (std::strcmp(line_, "CAL ARM 0") == 0) {
            arm(Mode::Calibration);
        } else if (armed_ && mode_ == Mode::Driver) {
            const auto result = command(driver_, line_);
            if (!result) {
                OS_LOG_WARN(tag_, "Unknown driver command.");
            } else if (*result == ActuatorError::Ok) {
                OS_LOG_INFO(tag_, "%s accepted. Current commanded angle %.1f deg.", line_, currentDeg());
            } else {
                OS_LOG_WARN(tag_, "%s refused (ActuatorError %u).", line_, static_cast<unsigned>(*result));
            }
        } else if (armed_ && mode_ == Mode::Calibration &&
                   std::strncmp(line_, manualPrefix_, std::strlen(manualPrefix_)) == 0) {
            requestManual(line_ + std::strlen(manualPrefix_));
        } else {
            OS_LOG_WARN(tag_, "Command refused in current mode. Use the startup command list.");
        }
    }

    void arm(Mode mode) {
        if (mode_ != Mode::Disarmed) {
            OS_LOG_WARN(tag_, "DETACH before arming or selecting another mode.");
            return;
        }
        mode_ = mode;
        bool ready;
        if (mode == Mode::Driver) {
            ready = driver_.begin() == ActuatorError::Ok;
        } else {
            ready = pwm::attachPwm(manualServo_, pin_, range_, mapPulse_(initialDeg_), channel_);
            manualDeg_ = targetDeg_ = initialDeg_;
            manualClockStarted_ = false;
        }
        if (!ready) {
            OS_LOG_ERROR(tag_, "ARM failed (HardwareFault).");
            disarm();
            return;
        }
        channel_ = pwm::routedChannel(pin_);
        armed_ = true;
        OS_LOG_INFO(tag_, "ARMED in %s mode. Initial commanded angle %.1f deg.",
                    mode == Mode::Driver ? "driver" : "manual calibration", currentDeg());
    }

    void disarm() {
        armed_ = false;
        if (mode_ == Mode::Driver) {
            driver_.detach();
        } else if (mode_ == Mode::Calibration) {
            pwm::detachPwm(manualServo_, pin_, channel_);
            targetDeg_ = manualDeg_;
            manualClockStarted_ = false;
        }
        if (pwm::routedChannel(pin_) >= 0) {
            OS_LOG_ERROR(tag_, "LEDC route still present. Output state unconfirmed. Retry DETACH.");
            return;
        }
        mode_ = Mode::Disarmed;
        channel_ = -1;
        pinMode(pin_, INPUT);
        OS_LOG_INFO(tag_, "DISARMED. GPIO is INPUT.");
    }

    void requestManual(const char* argument) {
        char* end = nullptr;
        errno = 0;
        const float angle = std::strtof(argument, &end);
        const int pulseUs = mapPulse_(angle);
        if (end == argument || *end != '\0' || errno == ERANGE || !range_.contains(pulseUs)) {
            OS_LOG_WARN(tag_, "Invalid manual angle.");
        } else if (angle == targetDeg_) {
            OS_LOG_INFO(tag_, "Manual target already set to %.1f deg.", targetDeg_);
        } else if (isMoving()) {
            OS_LOG_WARN(tag_, "Manual motion busy. Wait or DETACH.");
        } else {
            targetDeg_ = angle;
            manualClockStarted_ = false;
            OS_LOG_INFO(tag_, "Manual target %.1f deg (%d us).", angle, pulseUs);
        }
    }

    void tickManual(uint32_t nowMs) {
        if (!isMoving() || !pwm::stepDue(nowMs, lastManualStepAtMs_, manualClockStarted_)) {
            return;
        }
        const float nextDeg = pwm::stepToward(manualDeg_, targetDeg_);
        const int pulseUs = mapPulse_(nextDeg);
        if (!range_.contains(pulseUs)) {
            OS_LOG_ERROR(tag_, "Manual step would exceed PWM limits.");
            disarm();
            return;
        }
        manualServo_.writeMicroseconds(pulseUs);
        manualDeg_ = nextDeg;
    }

    const char* tag_;
    uint8_t pin_;
    float initialDeg_;
    pwm::PulseRange range_;
    const char* manualPrefix_;
    PulseMapping mapPulse_;
    Actuator driver_;
    Servo manualServo_;
    Mode mode_ = Mode::Disarmed;
    bool armed_ = false;
    int channel_ = -1;
    float manualDeg_ = 0.0f;
    float targetDeg_ = 0.0f;
    uint32_t lastManualStepAtMs_ = 0;
    bool manualClockStarted_ = false;
    char line_[48]{};
    size_t length_ = 0;
    bool tooLong_ = false;
};

}  // namespace orange_sorter::smoke
