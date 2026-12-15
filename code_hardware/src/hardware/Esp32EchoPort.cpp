#if defined(ESP_PLATFORM)
#include "hardware/Esp32EchoPort.hpp"

#include <esp_timer.h>
#include <soc/gpio_struct.h>

namespace orange_sorter::hardware {

bool Esp32EchoPort::begin() {
    const esp_err_t isrErr = gpio_install_isr_service(0);
    if (isrErr != ESP_OK && isrErr != ESP_ERR_INVALID_STATE) {
        return false;
    }
    if (gpio_set_intr_type(kEchoPin, GPIO_INTR_ANYEDGE) != ESP_OK ||
        gpio_isr_handler_add(kEchoPin, &isrHandler, this) != ESP_OK) {
        return false;
    }
    return drain();
}

application::EchoPort Esp32EchoPort::port() {
    return {this, &startPort, &snapshotPort, &stopPort};
}

void Esp32EchoPort::clearPending() {
    GPIO.status_w1tc = uint32_t{1} << config::Pins::kUltrasonicEcho;
}

bool Esp32EchoPort::drain() {
    const bool disabled = (gpio_intr_disable(kEchoPin) == ESP_OK);
    portENTER_CRITICAL(&mux_);
    capture_.cancel();
    clearPending();
    portEXIT_CRITICAL(&mux_);
    return disabled;
}

bool Esp32EchoPort::arm(uint32_t id, uint32_t& triggerEndUs) {
    if (!drain() || gpio_get_level(kEchoPin) != 0 || gpio_intr_enable(kEchoPin) != ESP_OK) {
        return false;
    }
    portENTER_CRITICAL(&mux_);
    clearPending();
    bool low = (gpio_get_level(kEchoPin) == 0);
    if (low) {
        detail::triggerPing();
        triggerEndUs = micros();
        low = (gpio_get_level(kEchoPin) == 0);
        if (low) {
            generation_ = id;
            capture_.begin(id, triggerEndUs);
        }
    }
    portEXIT_CRITICAL(&mux_);
    return low;
}

void IRAM_ATTR Esp32EchoPort::isrHandler(void* ctx) {
    auto& self = *static_cast<Esp32EchoPort*>(ctx);
    portENTER_CRITICAL_ISR(&self.mux_);
    const uint64_t stampUs = esp_timer_get_time();
    self.capture_.edge(self.generation_, gpio_get_level(kEchoPin) != 0,
                       static_cast<uint32_t>(stampUs), static_cast<uint32_t>(stampUs / 1000u));
    portEXIT_CRITICAL_ISR(&self.mux_);
}

bool Esp32EchoPort::startPort(void* ctx, uint32_t id, uint32_t& triggerEndUs) {
    return static_cast<Esp32EchoPort*>(ctx)->arm(id, triggerEndUs);
}

std::optional<detail::EchoPulse> Esp32EchoPort::snapshotPort(void* ctx) {
    auto& self = *static_cast<Esp32EchoPort*>(ctx);
    portENTER_CRITICAL(&self.mux_);
    const auto pulse = self.capture_.snapshot();
    portEXIT_CRITICAL(&self.mux_);
    return pulse;
}

bool Esp32EchoPort::stopPort(void* ctx) {
    return static_cast<Esp32EchoPort*>(ctx)->drain();
}

}  // namespace orange_sorter::hardware
#endif
