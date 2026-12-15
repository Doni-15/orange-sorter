#pragma once

#include <ESP32Servo.h>
#include <cstdint>

namespace orange_sorter::hardware {
    enum class GateState : uint8_t {
        Detached = 0,
        Closed,
        Opening,
        Open,
        Closing,
        Fault,
        Held
    };

    enum class ActuatorError : uint8_t {
        Ok = 0,
        NotInitialized,
        AngleOutOfBounds,
        Busy,
        HardwareFault
    };

    /**
     * @brief Non-blocking position commands for S1 (SG90 release gate and S-P09B stopper).
     *
     * Use one long-lived instance per configured pin. The caller keeps the gate closed
     * for Unknown classification and owns the interlock and settling interval.
     * Endpoint pulses and mounting remain provisional until physical calibration.
     */
    class GateActuator {
        public:
            GateActuator() = default;

            // Explicitly enable PWM and command the provisional closed setpoint.
            ActuatorError begin();

            // Stop PWM and cancel the pending target. The gate may move after detach.
            void detach();

            // Closing can reverse an opening motion while respecting the slew interval.
            ActuatorError commandClose();

            // Returns Busy if the gate is closing.
            ActuatorError commandOpen();

            // Advance at most one step using monotonic uint32_t uptime in milliseconds.
            void tick(uint32_t nowMs);

            // State and angle describe the last command, without physical position feedback.
            GateState state() const;
            float currentAngleDeg() const;
            bool isMoving() const;
            bool isReady();
            // Stop scheduling steps and preserve the last commanded PWM.
            void holdCommand();

        private:
            ActuatorError commandAngle(float targetDeg);
            void enterFault();

            Servo servo_;
            int pwmChannel_ = -1;
            GateState state_ = GateState::Detached;
            float currentAngleDeg_ = 0.0f;
            float targetAngleDeg_ = 0.0f;
            uint32_t lastStepAtMs_ = 0;
            bool slewClockStarted_ = false;
        };
}  // namespace orange_sorter::hardware
