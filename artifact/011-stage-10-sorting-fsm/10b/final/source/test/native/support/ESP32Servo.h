#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include <esp32-hal-periman.h>

inline constexpr int MIN_PULSE_WIDTH = 500;
inline constexpr int MAX_PULSE_WIDTH = 2500;

struct ESP32PWM {
    int pin = -1;
    int channel = -1;

    bool attached() { return channel >= 0; }
    int getChannel() { return channel; }
};

namespace test_servo {
enum class AttachResult { Normal, Rejected, NoLibraryAttach, NoRoute, MismatchedRoute };

struct Attach {
    uint8_t pin;
    int hertz;
    int minUs;
    int maxUs;
    int channel;
};

struct Write {
    uint8_t pin;
    int pulseUs;
};

inline AttachResult nextAttach = AttachResult::Normal;
inline bool failNextDetach = false;
inline std::array<ESP32PWM, 16> claims{};
inline std::array<int, 16> dutyUs{};
inline std::vector<Attach> attaches;
inline std::vector<Write> writes;
inline std::vector<uint8_t> detaches;
inline unsigned rejectedWrites = 0;
inline void (*beforeWrite)(uint8_t, int) = nullptr;

inline void reset() {
    routes.fill(Route{});
    claims.fill(ESP32PWM{});
    dutyUs.fill(0);
    attaches.clear();
    writes.clear();
    detaches.clear();
    nextAttach = AttachResult::Normal;
    failNextDetach = false;
    rejectedWrites = 0;
    beforeWrite = nullptr;
}

inline int pulseOn(uint8_t pin) {
    const int channel = routes[pin].channel;
    return channel >= 0 ? dutyUs[channel] : 0;
}
}

inline ESP32PWM* pwmFactory(int pin) {
    for (auto& claim : test_servo::claims) {
        if (claim.pin == pin) {
            return &claim;
        }
    }
    return nullptr;
}

inline bool ledcDetach(uint8_t pin) {
    using namespace test_servo;
    if (routes[pin].channel < 0) {
        return false;
    }
    if (failNextDetach) {
        failNextDetach = false;
        return false;
    }
    routes[pin] = {};
    return true;
}

class Servo {
public:
    void setPeriodHertz(int hertz) { hertz_ = hertz; }

    int attach(int pin, int minUs, int maxUs) {
        using namespace test_servo;
        const auto result = nextAttach;
        nextAttach = AttachResult::Normal;
        const auto free = std::find_if(claims.begin(), claims.end(),
                                       [](const ESP32PWM& claim) { return claim.channel < 0; });
        const int channel = static_cast<int>(free - claims.begin());
        pin_ = static_cast<uint8_t>(pin);
        minUs_ = minUs;
        maxUs_ = maxUs;
        attaches.push_back({pin_, hertz_, minUs_, maxUs_, channel});
        if (result == AttachResult::Rejected || free == claims.end()) {
            return -1;
        }
        if (result == AttachResult::NoLibraryAttach) {
            return 0;
        }
        *free = {pin_, channel};
        channel_ = channel;
        // The library can claim a channel even when Arduino fails to route the pin.
        if (routes[pin_].channel < 0 && result != AttachResult::NoRoute) {
            routes[pin_].channel = static_cast<int8_t>(
                result == AttachResult::MismatchedRoute ? channel + 1 : channel);
        }
        return channel;
    }

    bool attached() { return channel_ >= 0; }

    void writeMicroseconds(int pulseUs) {
        using namespace test_servo;
        if (beforeWrite) {
            beforeWrite(pin_, pulseUs);
        }
        if (!attached() || routes[pin_].channel != channel_ ||
            pulseUs < minUs_ || pulseUs > maxUs_) {
            ++rejectedWrites;
            return;
        }
        writes.push_back({pin_, pulseUs});
        dutyUs[channel_] = pulseUs;
    }

    void detach() {
        using namespace test_servo;
        if (attached()) {
            detaches.push_back(pin_);
            ledcDetach(pin_);
            claims[channel_] = {};
            channel_ = -1;
        }
    }

private:
    uint8_t pin_ = 0;
    int hertz_ = 50;
    int minUs_ = 0;
    int maxUs_ = 0;
    int channel_ = -1;
};
