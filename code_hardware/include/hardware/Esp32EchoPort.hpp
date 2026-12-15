#pragma once

#if defined(ESP_PLATFORM)
#include <Arduino.h>
#include <driver/gpio.h>

#include "application/UltrasonicSampler.hpp"
#include "config/Pins.hpp"

namespace orange_sorter::hardware {

static_assert(config::Pins::kUltrasonicEcho < 32, "Echo IRQ clear assumes GPIO < 32");

// Production GPIO edge-capture port for HC-SR04 (single-owner Core 1 + ISR mailbox).
class Esp32EchoPort {
public:
    bool begin();
    application::EchoPort port();

private:
    static constexpr gpio_num_t kEchoPin = static_cast<gpio_num_t>(config::Pins::kUltrasonicEcho);

    void clearPending();
    bool drain();
    bool arm(uint32_t id, uint32_t& triggerEndUs);

    static void IRAM_ATTR isrHandler(void* ctx);
    static bool startPort(void* ctx, uint32_t id, uint32_t& triggerEndUs);
    static std::optional<detail::EchoPulse> snapshotPort(void* ctx);
    static bool stopPort(void* ctx);

    portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
    detail::EchoCapture capture_{};
    uint32_t generation_ = 0u;
};

}  // namespace orange_sorter::hardware
#endif
