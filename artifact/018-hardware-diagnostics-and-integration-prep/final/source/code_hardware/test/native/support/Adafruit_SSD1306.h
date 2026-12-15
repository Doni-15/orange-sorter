#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "Wire.h"

inline constexpr uint8_t SSD1306_SWITCHCAPVCC = 0x02;
inline constexpr uint16_t SSD1306_WHITE = 1;

namespace test_oled {
struct Text {
    int16_t x;
    int16_t y;
    std::string value;
};

struct State {
    bool beginSucceeds = true;
    uint8_t address = 0;
    uint8_t vccMode = 0;
    uint8_t width = 0;
    uint8_t height = 0;
    int8_t resetPin = 0;
    bool wrap = true;
    bool frameFits = true;
    unsigned beginCalls = 0;
    unsigned flushes = 0;
    std::vector<Text> pending;
    std::vector<Text> visible;
};

inline State state;
}  // namespace test_oled

class Adafruit_SSD1306 {
public:
    Adafruit_SSD1306(uint8_t width, uint8_t height, TwoWire* wire, int8_t resetPin,
                     uint32_t clockDuring = 400000u, uint32_t clockAfter = 100000u)
        : width_(width), height_(height), wire_(wire), resetPin_(resetPin),
          clockDuring_(clockDuring), clockAfter_(clockAfter) {}

    bool begin(uint8_t vccMode, uint8_t address, bool reset = true, bool periphBegin = true) {
        auto& state = test_oled::state;
        ++state.beginCalls;
        state.address = address;
        state.vccMode = vccMode;
        state.width = width_;
        state.height = height_;
        state.resetPin = resetPin_;
        if (!state.beginSucceeds) {
            return false;
        }
        if (periphBegin) {
            wire_->begin();
        }
        if (reset && resetPin_ >= 0) {
            pinMode(static_cast<uint8_t>(resetPin_), OUTPUT);
        }
        clearDisplay();
        useTransferClock();
        return true;
    }

    void clearDisplay() {
        test_oled::state.pending.clear();
        for (auto& b : buffer_) {
            b = 0u;
        }
    }
    void setTextSize(uint8_t size) { size_ = size; }
    void setTextColor(uint16_t color) { color_ = color; }
    void setTextWrap(bool wrap) { test_oled::state.wrap = wrap; }

    void setCursor(int16_t x, int16_t y) {
        x_ = x;
        y_ = y;
    }

    void print(const char* text) {
        auto& state = test_oled::state;
        const std::string value(text);
        const auto right = x_ + static_cast<int>(value.size()) * 6 * size_;
        const auto bottom = y_ + 8 * size_;
        state.frameFits &= x_ >= 0 && y_ >= 0 && right <= width_ && bottom <= height_ && color_ == SSD1306_WHITE;
        state.pending.push_back({x_, y_, value});
        // Deterministic raster encoding into the 128x64 (1024-byte) GDDRAM page framebuffer
        // so incremental chunk diffs and GDDRAM oracles see exact per-character changes.
        if (y_ >= 0 && y_ < static_cast<int16_t>(height_) && x_ >= 0) {
            const std::size_t page = static_cast<std::size_t>(y_) / 8u;
            for (std::size_t idx = 0u; idx < value.size(); ++idx) {
                const uint8_t ch = static_cast<uint8_t>(value[idx]);
                const std::size_t baseCol = static_cast<std::size_t>(x_) + idx * 6u;
                for (std::size_t colOff = 0u; colOff < 6u; ++colOff) {
                    const std::size_t col = baseCol + colOff;
                    if (page < 8u && col < 128u) {
                        const uint8_t pattern =
                            (colOff == 5u) ? 0x00u : static_cast<uint8_t>((ch ^ (0xA5u + colOff * 17u)) | 0x01u);
                        buffer_[page * 128u + col] = (ch == ' ') ? 0x00u : pattern;
                    }
                }
            }
        }
    }

    uint8_t* getBuffer() { return buffer_; }

    void display() {
        useTransferClock();
        auto& state = test_oled::state;
        state.visible = state.pending;
        ++state.flushes;
    }

private:
    void useTransferClock() {
        wire_->setClock(clockDuring_);
        wire_->setClock(clockAfter_);
    }

    uint8_t width_;
    uint8_t height_;
    TwoWire* wire_;
    int8_t resetPin_;
    uint32_t clockDuring_;
    uint32_t clockAfter_;
    uint8_t size_ = 1;
    uint16_t color_ = SSD1306_WHITE;
    int16_t x_ = 0;
    int16_t y_ = 0;
    uint8_t buffer_[1024]{};
};
