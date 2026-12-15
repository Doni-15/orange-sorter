#pragma once

#include <algorithm>
#include <array>
#include <vector>

#include <Wire.h>

namespace stage5_test {

// Register-level model with an independent virtual clock and conversion IDs.
// Channel indexes follow the TCS34725 register order C, R, G, B.
struct TcsExposureModel {
    enum class Fault { None, Nack, Short, MissingByte };
    struct Transfer {
        uint8_t command;
        uint32_t frame;
        uint64_t atUs;
        uint8_t value;
    };

    std::vector<Transfer> reads;
    std::vector<uint8_t> enables;
    std::vector<uint64_t> enableTimes;
    unsigned transactions = 0;
    unsigned faultTransaction = 0;
    unsigned wrongEnableReadAt = 0;
    Fault fault = Fault::None;
    uint8_t enable = 0;
    uint8_t atime = 0;
    uint8_t gain = 0;
    bool matched = true;
    bool peerPresent = false;
    bool retainAvalid = false;
    unsigned staleAtPosition = 0;
    unsigned missingAtPosition = 0;
    bool constantCounts = false;
    uint32_t firstExposureUs = 50400;
    uint32_t subsequentExposureUs = 50400;
    uint32_t frame = 0;
    unsigned batchPosition = 0;
    unsigned clipPosition = 0;
    unsigned clipChannel = 0;
    uint16_t clipValue = 21504;
    unsigned intraTransactionDelay = 0;
    uint32_t additionalDelayUs = 0;
    uint32_t blueCompletionUs = 0;

    void startObservation() {
        observing_ = true;
        reads.clear();
        enables.clear();
        enableTimes.clear();
        transactions = 0;
        batchPosition = 0;
    }

    TwoWire::Exchange exchange(const TwoWire::Exchange& request) {
        auto reply = request;
        ++transactions;
        test_clock::advance(50);
        if (transactions == intraTransactionDelay) {
            test_clock::advance(additionalDelayUs);
        }
        publish();
        if (peerPresent && request.address == 0x3C && request.tx.empty() && request.requestedBytes == 0) {
            return reply;
        }
        if (request.address != 0x29 || (transactions == faultTransaction && fault == Fault::Nack)) {
            reply.status = 2;
            return reply;
        }
        if (request.tx.empty() && request.requestedBytes == 0) {
            return reply;  // Address probe or STOP after an unqueued pointer.
        }
        if (request.tx.size() == 2 && request.requestedBytes == 0) {
            switch (request.tx.front()) {
                case 0x80: setEnable(request.tx[1]); break;
                case 0x81: atime = request.tx[1]; break;
                case 0x8F: gain = request.tx[1]; break;
                default: matched = false; break;
            }
        } else if (request.tx.size() == 1 && request.requestedBytes != 0) {
            const uint8_t command = request.tx.front();
            if (request.requestedBytes == 1) {
                const uint8_t value = readRegister(command);
                reply.rx = {value};
                reads.push_back({command, frame, test_clock::nowUs, value});
            } else if (request.requestedBytes == 2 && command >= 0xB4 &&
                       command <= 0xBA && command % 2 == 0) {
                if (command == 0xBA && blueCompletionUs != 0) {
                    const uint64_t targetUs = enabledAtUs_ + blueCompletionUs;
                    if (targetUs > test_clock::nowUs) {
                        test_clock::advance(static_cast<uint32_t>(targetUs - test_clock::nowUs));
                    }
                    publish();
                }
                const unsigned channel = (command - 0xB4) / 2;
                uint16_t value = counts_[channel];
                if (observing_ && batchPosition != 0 && batchPosition == clipPosition &&
                    clipChannel == channel) {
                    value = clipValue;
                }
                reply.rx = {static_cast<uint8_t>(value), static_cast<uint8_t>(value >> 8)};
                reads.push_back({command, frame, test_clock::nowUs, reply.rx.front()});
            } else {
                matched = false;
            }
        } else {
            matched = false;
        }

        if (transactions == faultTransaction && !reply.rx.empty()) {
            if (fault == Fault::MissingByte) {
                reply.reportedReadCount = reply.rx.size();
            }
            if (fault == Fault::Short || fault == Fault::MissingByte) {
                reply.rx.pop_back();
            }
        }
        return reply;
    }

private:
    void setEnable(uint8_t value) {
        const bool wasRunning = (enable & 3) == 3;
        enable = value;
        enables.push_back(value);
        enableTimes.push_back(test_clock::nowUs);
        if ((enable & 3) != 3) {
            if (wasRunning && observing_) {
                ++batchPosition;
            }
            if (!retainAvalid && (!observing_ || batchPosition != staleAtPosition)) {
                avalid_ = false;
            }
        } else if (!wasRunning) {
            enabledAtUs_ = test_clock::nowUs;
            nextExposureAtUs_ = enabledAtUs_ + firstExposureUs;
        }
    }

    uint8_t readRegister(uint8_t command) {
        switch (command) {
            case 0x80: return transactions == wrongEnableReadAt ? 1 : enable;
            case 0x81: return atime;
            case 0x8F: return gain;
            case 0x92: return 0x44;
            case 0x93:
                return avalid_ && (!observing_ || batchPosition != missingAtPosition) ? 1 : 0;
            default:
                matched = false;
                return 0;
        }
    }

    void publish() {
        if ((enable & 3) != 3 || test_clock::nowUs < nextExposureAtUs_) {
            return;
        }
        const auto frames = 1 + (test_clock::nowUs - nextExposureAtUs_) / subsequentExposureUs;
        nextExposureAtUs_ += frames * subsequentExposureUs;
        frame += static_cast<uint32_t>(frames);
        avalid_ = true;
        for (unsigned channel = 0; channel < counts_.size(); ++channel) {
            counts_[channel] = static_cast<uint16_t>(100 + channel * 100 + (constantCounts ? 0 : frame % 128));
        }
    }

    bool observing_ = false;
    bool avalid_ = false;
    uint64_t enabledAtUs_ = 0;
    uint64_t nextExposureAtUs_ = 0;
    std::array<uint16_t, 4> counts_{};
};

}  // namespace stage5_test
