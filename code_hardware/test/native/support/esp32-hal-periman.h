#pragma once

#include <array>
#include <cstdint>

enum peripheral_bus_type_t { ESP32_BUS_TYPE_LEDC };

namespace test_servo {
struct Route {
    int8_t channel = -1;
};

inline std::array<Route, 256> routes{};
}

inline void* perimanGetPinBus(uint8_t pin, peripheral_bus_type_t type) {
    auto& route = test_servo::routes[pin];
    return type == ESP32_BUS_TYPE_LEDC && route.channel >= 0 ? &route : nullptr;
}

inline int8_t perimanGetPinBusNum(uint8_t pin) {
    return test_servo::routes[pin].channel;
}
