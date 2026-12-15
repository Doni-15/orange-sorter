#pragma once

#include <Arduino.h>
#include <ESP32Servo.h>
#include <esp32-hal-periman.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "../../config/HardwareConfig.hpp"
#include "../../config/Pins.hpp"
#include "../../config/SystemConfig.hpp"

namespace orange_sorter::hardware::detail {
    using config::HardwareConfig;
    using config::SystemConfig;

    struct PulseRange {
        int minUs;
        int maxUs;

        bool contains(int pulseUs) const {
            return minUs >= MIN_PULSE_WIDTH 
                && maxUs <= MAX_PULSE_WIDTH 
                && pulseUs >= minUs
                && pulseUs <= maxUs
            ;
        }
    };

    inline constexpr PulseRange kS1PulseRange{
        HardwareConfig::kServoS1MinPulseUs, HardwareConfig::kServoS1MaxPulseUs
    };

    inline constexpr PulseRange kS2FullPulseRange{
        HardwareConfig::kServoS2MinPulseUs, HardwareConfig::kServoS2MaxPulseUs
    };
        
    inline constexpr float kServoScaleDeg = 180.0f;

    inline int interpolatePulseUs(PulseRange range, float fraction) {
        return static_cast<int>(std::lround(range.minUs + fraction * (range.maxUs - range.minUs)));
    }

    inline int s1PulseUs(float mechanicalDeg, bool inverted = HardwareConfig::kServoS1InvertedMount) {
        constexpr float minDeg = HardwareConfig::kServoS1MinAngleDeg;
        constexpr float maxDeg = HardwareConfig::kServoS1MaxAngleDeg;
        static_assert(minDeg < maxDeg);

        if (!(mechanicalDeg >= minDeg && mechanicalDeg <= maxDeg)) {
            return 0;
        }

        const float fraction = (mechanicalDeg - minDeg) / (maxDeg - minDeg);
        return interpolatePulseUs(kS1PulseRange, inverted ? 1.0f - fraction : fraction);
    }

    inline int s2PulseUs(float mechanicalDeg, bool inverted = HardwareConfig::kServoS2InvertedMount) {
        if (!(mechanicalDeg >= HardwareConfig::kServoS2MinMechAngleDeg 
            && mechanicalDeg <= HardwareConfig::kServoS2MaxMechAngleDeg)
        ){
            return 0;
        }
        const float servoDeg = HardwareConfig::kServoS2CenterOffsetDeg +
            (inverted ? -mechanicalDeg : mechanicalDeg)
        ;

        if (!(servoDeg >= 0.0f && servoDeg <= kServoScaleDeg)) {
            return 0;
        }

        return interpolatePulseUs(kS2FullPulseRange, servoDeg / kServoScaleDeg);
    }

    inline PulseRange s2PulseRange() {
        const int lowerAngleUs = s2PulseUs(HardwareConfig::kServoS2MinMechAngleDeg);
        const int upperAngleUs = s2PulseUs(HardwareConfig::kServoS2MaxMechAngleDeg);

        return {std::min(lowerAngleUs, upperAngleUs), std::max(lowerAngleUs, upperAngleUs)};
    }

    inline int routedChannel(uint8_t pin) {
        return perimanGetPinBus(pin, ESP32_BUS_TYPE_LEDC) ? perimanGetPinBusNum(pin) : -1;
    }

    inline uint8_t otherActuatorPin(uint8_t pin) {
        return pin == config::Pins::kServoGateS1Pwm
            ? config::Pins::kServoGuideS2Pwm
            : config::Pins::kServoGateS1Pwm
        ;
    }

    inline bool pwmIsRouted(Servo& servo, uint8_t pin, int channel) {
        return channel >= 0 && servo.attached() 
            && routedChannel(pin) == channel 
            && routedChannel(otherActuatorPin(pin)) != channel
        ;
    }

    inline bool detachPwm(Servo& servo, uint8_t pin, int& ownedChannel) {
        const int registered = routedChannel(pin);
        if (registered >= 0 && registered != ownedChannel) {
            // A different owner now has this pin. Do not detach its route.
            return false;
        }

        if (servo.attached()) {
            servo.detach();
        } 
        else if (registered >= 0) {
            // The library clears its own flag even when its HAL detach fails.
            ledcDetach(pin);
        }

        if (routedChannel(pin) >= 0) {
            return false;
        }

        ownedChannel = -1;
        return true;
    }

    inline bool attachPwm(Servo& servo, uint8_t pin, PulseRange range, int initialUs, int& ownedChannel) {
        if (!range.contains(initialUs) || !detachPwm(servo, pin, ownedChannel)) {
            return false;
        }

        const uint8_t otherPin = otherActuatorPin(pin);
        const int otherChannel = routedChannel(otherPin);

        if (otherChannel >= 0) {
            // LEDC can share a channel across pins. A failed detach can leave a
            // route after Servo has released its allocation, so do not allocate yet.
            auto* otherClaim = pwmFactory(otherPin);
            if (!otherClaim || !otherClaim->attached() || otherClaim->getChannel() != otherChannel) {
                return false;
            }
        }

        // The caller exclusively owns the configured pin during this synchronous attach.
        servo.setPeriodHertz(HardwareConfig::kServoPwmFrequencyHz);
        ownedChannel = servo.attach(pin, range.minUs, range.maxUs);

        if (!pwmIsRouted(servo, pin, ownedChannel)) {
            // Any new route on this previously unoccupied pin belongs to this attempt.
            ownedChannel = routedChannel(pin);
            detachPwm(servo, pin, ownedChannel);
            return false;
        }
        servo.writeMicroseconds(initialUs);
        return true;
    }

    inline bool stepDue(uint32_t nowMs, uint32_t& lastStepAtMs, bool& clockStarted) {
        if (!clockStarted) {
            lastStepAtMs = nowMs;
            clockStarted = true;
            return false;
        }

        if (nowMs - lastStepAtMs < SystemConfig::kServoRampStepIntervalMs) {
            return false;
        }

        lastStepAtMs = nowMs;
        return true;
    }

    inline float stepToward(float currentDeg, float targetDeg) {
        constexpr float stepDeg = SystemConfig::kServoRampStepDeg;
        const float remainingDeg = targetDeg - currentDeg;

        return std::fabs(remainingDeg) <= stepDeg
            ? targetDeg
            : currentDeg + std::copysign(stepDeg, remainingDeg)
        ;
    }
}