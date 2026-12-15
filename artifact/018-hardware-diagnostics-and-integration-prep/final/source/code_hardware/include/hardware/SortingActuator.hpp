#pragma once

#include <cstdint>
#include <optional>

#include "hardware/GateActuator.hpp"
#include "models/ClassificationResult.hpp"

namespace orange_sorter::hardware {
    /**
     * @brief Non-blocking position commands for S2 (MG996R three-way guide).
     *
     * Use one long-lived instance per configured pin. The caller owns the gate
     * interlock and the physical settling interval. Endpoints remain provisional.
     */
    class SortingActuator {
        public:
            SortingActuator() = default;

            // Explicitly enable PWM and command the provisional center (W2) setpoint.
            ActuatorError begin();

            // Stop PWM and cancel the pending target. The guide may move after detach.
            void detach();

            // Reject None and invalid bins. A different valid target while moving returns Busy.
            ActuatorError commandBin(models::TargetBin bin);

            // Request the center (W2) setpoint.
            ActuatorError commandStandby();

            // Advance at most one step using monotonic uint32_t uptime in milliseconds.
            void tick(uint32_t nowMs);

            // Angle and motion completion describe the command, without physical feedback.
            float currentAngleDeg() const;
            bool isMoving() const;
            bool isReady();
            void holdCommand();
            static std::optional<float> angleForBin(models::TargetBin bin);

        private:
            void enterFault();

            Servo servo_;
            int pwmChannel_ = -1;
            ActuatorError status_ = ActuatorError::NotInitialized;
            float currentAngleDeg_ = 0.0f;
            float targetAngleDeg_ = 0.0f;
            uint32_t lastStepAtMs_ = 0;
            bool slewClockStarted_ = false;
    };

}  // namespace orange_sorter::hardware
