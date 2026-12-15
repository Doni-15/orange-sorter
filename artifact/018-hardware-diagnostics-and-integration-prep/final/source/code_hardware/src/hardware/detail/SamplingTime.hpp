#pragma once

#include <Arduino.h>
#include <cstdint>

namespace orange_sorter::hardware::detail {
    inline uint32_t elapsedUs(uint32_t startUs) {
        return static_cast<uint32_t>(micros()) - startUs;
    }

    inline bool waitAtLeastUs(uint32_t durationUs) {
        constexpr uint32_t kUsPerMs = 1000;
        // Arduino-ESP32 delay yields to the scheduler and can wake within one
        // tick of its requested duration. Keep the fine delay bounded.
        constexpr uint32_t kMaxFineWaitUs = 2 * kUsPerMs;
        const uint32_t startUs = micros();
        delay(durationUs / kUsPerMs);
        const uint32_t sleptUs = elapsedUs(startUs);

        if (sleptUs >= durationUs) {
            return true;
        }

        const uint32_t remainingUs = durationUs - sleptUs;
        if (remainingUs > kMaxFineWaitUs) {
            return false;
        }

        delayMicroseconds(remainingUs);
        return elapsedUs(startUs) >= durationUs;
    }
}  // namespace orange_sorter::hardware::detail
