#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

inline constexpr uint8_t LOW = 0x0;
inline constexpr uint8_t HIGH = 0x1;
inline constexpr uint8_t INPUT = 0x01;
inline constexpr uint8_t OUTPUT = 0x03;

namespace test_clock {
inline uint32_t uptimeMs = 0;
inline uint32_t waitedUs = 0;

// Optional unified virtual clock for acquisition tests. Legacy suites can
// still control uptime and the trace of short waits independently.
inline bool virtualTime = false;
inline uint64_t nowUs = 0;
inline uint32_t extraDelayUs = 0;
inline void (*beforeMicros)() = nullptr;
inline void advance(uint32_t us) {
    waitedUs += us;
    if (virtualTime) {
        nowUs += us;
    }
}
}  // namespace test_clock

inline uint32_t millis() {
    return test_clock::virtualTime ? static_cast<uint32_t>(test_clock::nowUs / 1000)
                                   : test_clock::uptimeMs;
}

inline void delayMicroseconds(uint32_t us) {
    test_clock::advance(us);
}

inline uint32_t micros() {
    if (test_clock::beforeMicros) {
        test_clock::beforeMicros();
    }
    return test_clock::virtualTime ? static_cast<uint32_t>(test_clock::nowUs)
                                   : test_clock::waitedUs;
}

inline void delay(uint32_t ms) {
    test_clock::advance(ms * 1000 + test_clock::extraDelayUs);
}

namespace test_gpio {
enum class Operation : uint8_t { Mode, Write, PulseIn };

struct Call {
    Operation operation;
    uint8_t pin;
    uint8_t value;
    uint32_t atUs;
    unsigned long timeoutUs = 0;
    uint32_t finishedAtUs = 0;
};

struct Echo {
    std::optional<uint32_t> previousHighUs = 0u;
    std::optional<uint32_t> waitForRiseUs;
    std::optional<uint32_t> pulseWidthUs;
};

struct State {
    std::array<uint8_t, 256> modes{};
    std::array<uint8_t, 256> levels{};
    std::vector<Call> calls;
    Echo echo;
    std::deque<Echo> scriptedEchoes;
    bool useEchoScript = false;
    bool echoScriptExhausted = false;
    std::optional<unsigned long> forcedPulseUs;  // Defensive-return test only.
};

inline State state;

inline bool waitForEdge(std::optional<uint32_t> delayUs, unsigned long& remainingUs) {
    if (!delayUs || *delayUs > remainingUs) {
        test_clock::advance(remainingUs);
        return false;
    }
    test_clock::advance(*delayUs);
    remainingUs -= *delayUs;
    return true;
}
}  // namespace test_gpio

inline void pinMode(uint8_t pin, uint8_t mode) {
    auto& state = test_gpio::state;
    state.calls.push_back({test_gpio::Operation::Mode, pin, mode, test_clock::waitedUs});
    state.modes[pin] = mode;
}

inline void digitalWrite(uint8_t pin, uint8_t level) {
    auto& state = test_gpio::state;
    state.calls.push_back({test_gpio::Operation::Write, pin, level, test_clock::waitedUs});
    if (state.modes[pin] == OUTPUT) {
        state.levels[pin] = level;
    }
}

inline unsigned long pulseIn(uint8_t pin, uint8_t level, unsigned long timeoutUs) {
    auto& state = test_gpio::state;
    state.calls.push_back({test_gpio::Operation::PulseIn, pin, level, test_clock::waitedUs, timeoutUs});
    const auto finish = [&](unsigned long durationUs) {
        state.calls.back().finishedAtUs = test_clock::waitedUs;
        return durationUs;
    };
    if (state.modes[pin] != INPUT || level != HIGH) {
        return finish(0);
    }
    if (state.forcedPulseUs) {
        return finish(*state.forcedPulseUs);
    }

    // Model the shared deadline in Arduino-ESP32 wiring_pulse.c at µs resolution.
    unsigned long remainingUs = timeoutUs;
    auto echo = state.echo;
    if (state.useEchoScript) {
        if (state.scriptedEchoes.empty()) {
            state.echoScriptExhausted = true;
            return finish(0);
        }
        echo = state.scriptedEchoes.front();
        state.scriptedEchoes.pop_front();
    }
    if (!test_gpio::waitForEdge(echo.previousHighUs, remainingUs) ||
        !test_gpio::waitForEdge(echo.waitForRiseUs, remainingUs) ||
        !test_gpio::waitForEdge(echo.pulseWidthUs, remainingUs)) {
        return finish(0);
    }
    return finish(*echo.pulseWidthUs);
}
