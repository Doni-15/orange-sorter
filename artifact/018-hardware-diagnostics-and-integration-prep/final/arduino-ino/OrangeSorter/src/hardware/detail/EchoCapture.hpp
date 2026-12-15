#pragma once

#include <cstdint>
#include <optional>

#include "../../config/HardwareConfig.hpp"

namespace orange_sorter::hardware::detail {
    struct EchoPulse {
        uint32_t generation;
        uint32_t widthUs;
        uint32_t capturedAtUs;
        uint32_t capturedAtMs;
    };

    // Port must serialize begin/edge/snapshot/cancel and clear latched GPIO status
    // before each re-arm. ISR captures only edges and timestamps. No hardware polls.
    class EchoCapture {
    public:
        void begin(uint32_t generation, uint32_t triggerEndUs) {
            generation_ = generation;
            triggerEndUs_ = triggerEndUs;
            phase_ = Phase::Rise;
            pulse_.reset();
        }

        void edge(uint32_t generation, bool high, uint32_t atUs, uint32_t atMs) {
            if (generation != generation_ || atUs - triggerEndUs_ >= timeoutUs) {
                return;
            }
            if (phase_ == Phase::Rise && high) {
                riseAtUs_ = atUs;
                phase_ = Phase::Fall;
            } else if (phase_ == Phase::Fall) {
                const uint32_t widthUs = atUs - riseAtUs_;
                if (high || widthUs == 0 || widthUs >= timeoutUs) {
                    phase_ = Phase::Idle;
                    return;
                }
                pulse_ = EchoPulse{generation, widthUs, atUs, atMs};
                phase_ = Phase::Idle;
            }
        }

        std::optional<EchoPulse> snapshot() const { return pulse_; }

        void cancel() {
            phase_ = Phase::Idle;
            pulse_.reset();
        }

    private:
        static constexpr uint32_t timeoutUs = config::HardwareConfig::kHcSr04EchoTimeoutUs;
        enum class Phase : uint8_t { Idle, Rise, Fall };
        Phase phase_ = Phase::Idle;
        uint32_t generation_ = 0;
        uint32_t triggerEndUs_ = 0;
        uint32_t riseAtUs_ = 0;
        std::optional<EchoPulse> pulse_{};
    };
}  // namespace orange_sorter::hardware::detail
