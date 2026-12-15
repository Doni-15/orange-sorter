#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

#include "Arduino.h"

class TwoWire {
public:
    struct Exchange {
        std::vector<uint8_t> tx;
        std::size_t requestedBytes = 0;
        std::vector<uint8_t> rx = {};
        uint8_t status = 0;
        std::optional<std::size_t> reportedReadCount = std::nullopt;
        uint8_t address = 0x29;
    };

    using Peripheral = Exchange (*)(const Exchange&);
    Peripheral peripheral = nullptr;
    std::optional<std::size_t> rejectWriteCall;
    std::size_t writeCalls = 0;

    std::deque<Exchange> expected;
    std::vector<uint32_t> transferTimesUs;
    bool beginSucceeds = true;
    bool rejectNextWrite = false;
    bool matched = true;
    int sda = -1;
    int scl = -1;
    uint32_t clockHz = 0;
    uint16_t timeoutMs = 50;
    unsigned beginCalls = 0;
    std::vector<uint32_t> clockChangesHz;
    std::vector<uint16_t> timeoutChangesMs;
    std::vector<uint16_t> txTimeoutsMs;

    bool begin(int sdaPin = -1, int sclPin = -1, uint32_t frequencyHz = 0) {
        ++beginCalls;
        sda = sdaPin;
        scl = sclPin;
        clockHz = frequencyHz;
        return beginSucceeds;
    }

    void setTimeOut(uint16_t timeOutMillis) {
        timeoutMs = timeOutMillis;
        timeoutChangesMs.push_back(timeOutMillis);
    }

    uint16_t getTimeOut() const {
        return timeoutMs;
    }

    bool setClock(uint32_t frequencyHz) {
        clockHz = frequencyHz;
        clockChangesHz.push_back(frequencyHz);
        return true;
    }

    void beginTransmission(uint8_t address) {
        matched &= state_ == State::Idle;
        address_ = address;
        tx_.clear();
        state_ = State::Writing;
    }

    std::size_t write(uint8_t value) {
        if (state_ != State::Writing) {
            matched = false;
            return 0;
        }
        if (++writeCalls == rejectWriteCall || rejectNextWrite) {
            rejectNextWrite = false;
            return 0;
        }
        tx_.push_back(value);
        return 1;
    }

    uint8_t endTransmission(bool sendStop = true) {
        if (state_ != State::Writing) {
            matched = false;
            return 4;
        }
        if (!sendStop) {
            state_ = State::RepeatedStartPending;
            return 0;
        }
        state_ = State::Idle;
        return consume(0).status;
    }

    std::size_t requestFrom(uint8_t address, std::size_t count, bool sendStop) {
        // Stage 1 expects a combined write/read. A standalone read would not
        // send the register command queued by beginTransmission/write.
        const bool combinedRead = address == address_ && state_ == State::RepeatedStartPending && sendStop;
        state_ = State::Idle;
        rx_.clear();
        if (!combinedRead) {
            matched = false;
            return 0;
        }
        const auto exchange = consume(count);
        if (exchange.status != 0) {
            return 0;
        }
        rx_.assign(exchange.rx.begin(), exchange.rx.end());
        return exchange.reportedReadCount.value_or(rx_.size());
    }

    int read() {
        if (rx_.empty()) {
            return -1;
        }
        const int value = rx_.front();
        rx_.pop_front();
        return value;
    }

private:
    enum class State { Idle, Writing, RepeatedStartPending };

    Exchange consume(std::size_t count) {
        transferTimesUs.push_back(test_clock::waitedUs);
        txTimeoutsMs.push_back(timeoutMs);
        if (peripheral != nullptr) {
            return peripheral({tx_, count, {}, 0, std::nullopt, address_});
        }
        if (expected.empty()) {
            matched = false;
            return {{}, 0, {}, 4};
        }
        const auto exchange = expected.front();
        expected.pop_front();
        matched &= exchange.address == address_ && exchange.tx == tx_ && exchange.requestedBytes == count;
        return exchange;
    }

    State state_ = State::Idle;
    uint8_t address_ = 0;
    std::vector<uint8_t> tx_;
    std::deque<uint8_t> rx_;
};

inline TwoWire Wire;
