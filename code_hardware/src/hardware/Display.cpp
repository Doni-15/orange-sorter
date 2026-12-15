#include "hardware/Display.hpp"

#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>

#include "config/HardwareConfig.hpp"
#include "config/Pins.hpp"

namespace orange_sorter::hardware {
    namespace {
        using config::HardwareConfig;
        using config::Pins;

        // Adafruit GFX's default font at text size 1 occupies 6 × 8 pixels per cell.
        constexpr uint8_t kGlyphWidthPx = 6;
        constexpr uint8_t kGlyphHeightPx = 8;
        constexpr std::size_t kColumns = HardwareConfig::kOledWidthPx / kGlyphWidthPx;
        constexpr uint8_t kRows = HardwareConfig::kOledHeightPx / kGlyphHeightPx;
        constexpr std::size_t kValueColumns = 8;
        constexpr uint8_t kWireOk = 0;
        constexpr uint8_t kWireAddressNack = 2;
        constexpr uint8_t kSsd1306CtrlCommand = 0x00u;
        constexpr uint8_t kSsd1306CtrlData = 0x40u;
        constexpr uint8_t kSsd1306CmdColumnAddr = 0x21u;
        constexpr uint8_t kSsd1306CmdPageAddr = 0x22u;
        constexpr const char* kMissing = "--";
        static_assert(kColumns >= 21 && kRows >= 8, "SSD1306 summary requires 21 columns and 8 rows");
        static_assert(HardwareConfig::kOledWidthPx == 128 && HardwareConfig::kOledHeightPx == 64,
                      "Incremental chunk addressing assumes 128x64 (1024 B) SSD1306 GDDRAM");

        Adafruit_SSD1306& displayDevice() {
            static Adafruit_SSD1306 screen(
                HardwareConfig::kOledWidthPx,
                HardwareConfig::kOledHeightPx, &Wire,
                HardwareConfig::kOledResetPin, HardwareConfig::kI2cClockHz,
                HardwareConfig::kI2cClockHz
            );
            return screen;
        }

        uint8_t probe() {
            Wire.beginTransmission(HardwareConfig::kOledI2cAddress);
            return Wire.endTransmission();
        }

        uint32_t readNowUs(const DisplayClockPort* optionalClock) {
            if (optionalClock != nullptr && optionalClock->nowUs != nullptr) {
                return optionalClock->nowUs(optionalClock->context);
            }
            return micros();
        }

        // RAII Wire timeout guard: guarantees previous I2C timeout is ALWAYS restored on every exit
        // path (success, NACK, write error, timeout, or early return). Single-owner STD-I2C-01 bus.
        struct ScopedWireTimeout {
            uint16_t previousMs;
            explicit ScopedWireTimeout(uint16_t temporaryMs)
                : previousMs(Wire.getTimeOut()) {
                Wire.setTimeOut(temporaryMs);
            }
            ~ScopedWireTimeout() {
                Wire.setTimeOut(previousMs);
            }
        };

        void drawLine(uint8_t row, const char* text) {
            auto& screen = displayDevice();
            screen.setCursor(0, row * kGlyphHeightPx);
            screen.print(text);
        }

        void drawStatusText(uint8_t row, uint8_t endRow, const char* text) {
            if (!text || !*text) {
                drawLine(row, "-");
                return;
            }

            for (; row < endRow && *text; ++row) {
                char line[kColumns + 1]{};
                for (std::size_t col = 0; col < kColumns && *text; ++col, ++text) {
                    line[col] = (*text >= ' ' && *text <= '~') ? *text : '?';
                }

                if (row + 1 == endRow && *text) {
                    std::snprintf(line + kColumns - 3, 4, "...");
                }

                drawLine(row, line);
            }
        }

        const char* maturityLabel(models::MaturityCategory category) {
            switch (category) {
                case models::MaturityCategory::Mentah: return "Mentah";
                case models::MaturityCategory::SetengahMatang: return "Set.Mat";
                case models::MaturityCategory::Matang: return "Matang";
                default: return kMissing;
            }
        }

        const char* sizeLabel(models::SizeCategory category) {
            switch (category) {
                case models::SizeCategory::Kecil: return "Kecil";
                case models::SizeCategory::Sedang: return "Sedang";
                case models::SizeCategory::Besar: return "Besar";
                default: return kMissing;
            }
        }

        const char* gradeLabel(models::BusinessGrade grade) {
            switch (grade) {
                case models::BusinessGrade::NotApplicable: return "N/A";
                case models::BusinessGrade::Ekonomis: return "Ekonomis";
                case models::BusinessGrade::Standar: return "Standar";
                case models::BusinessGrade::Premium: return "Premium";
                default: return kMissing;
            }
        }

        const char* formatValue(char (&text)[kValueColumns + 1], const char* format, float value) {
            if (!std::isfinite(value)) {
                return kMissing;
            }

            const int length = std::snprintf(text, sizeof(text), format, static_cast<double>(value));
            return length >= 0 && static_cast<std::size_t>(length) < sizeof(text) ? text : kMissing;
        }
    }  // namespace

    uint8_t Display::countBits64(uint64_t mask) {
        uint8_t count = 0u;
        while (mask != 0u) {
            mask &= (mask - 1u);
            ++count;
        }
        return count;
    }

    void Display::syncShadowAfterFullFlush() {
        const uint8_t* buf = displayDevice().getBuffer();
        if (buf != nullptr) {
            std::memcpy(lastSentBuffer_, buf, sizeof(lastSentBuffer_));
        } else {
            std::memset(lastSentBuffer_, 0, sizeof(lastSentBuffer_));
        }
        dirtyChunkMask_ = 0u;
        flushActive_ = false;
        preempted_ = false;
        addressWindowPrepared_ = false;
        preparedChunkIdx_ = 0u;
        chunksSentThisFrame_ = 0u;
    }

    void Display::recomputeDirtyMask() {
        const uint8_t* buf = displayDevice().getBuffer();
        if (buf == nullptr) {
            dirtyChunkMask_ = 0u;
            return;
        }
        uint64_t mask = 0u;
        for (uint8_t chunk = 0u; chunk < kTotalChunks; ++chunk) {
            const std::size_t offset = static_cast<std::size_t>(chunk) * kIncrementalChunkBytes;
            if (std::memcmp(buf + offset, lastSentBuffer_ + offset, kIncrementalChunkBytes) != 0) {
                mask |= (uint64_t{1} << chunk);
            }
        }
        dirtyChunkMask_ = mask;
    }

    void Display::renderStatusIntoBuffer(const char* title, const char* detail, bool isOnline) {
        displayDevice().clearDisplay();
        drawLine(0, isOnline ? "[ONLINE]" : "[OFFLINE]");
        drawStatusText(1, 2, title);
        drawStatusText(2, kRows, detail);
    }

    void Display::renderSortingSummaryIntoBuffer(
        const models::SortingRecord& record,
        const SortingCountersSnapshot& counters,
        bool isOnline
    ) {
        displayDevice().clearDisplay();
        drawLine(0, isOnline ? "[ONLINE]" : "[OFFLINE]");

        char line[kColumns + 1];
        const auto& color = record.measurement.color;

        if (color.valid) {
            std::snprintf(
                line, sizeof(line), "RGB %u/%u/%u", static_cast<unsigned>(color.red),
                static_cast<unsigned>(color.green), static_cast<unsigned>(color.blue)
            );
            drawLine(1, line);
        } else {
            drawLine(1, "RGB --");
        }

        char value[kValueColumns + 1];
        const auto& size = record.measurement.size;
        const auto& classification = record.classification;

        const char* diameter = size.valid
            ? formatValue(value, "%.2f cm", size.estimatedDiameterMm / 10.0f)
            : kMissing;

        const char* grade = classification.valid ? gradeLabel(classification.businessGrade) : kMissing;
        std::snprintf(line, sizeof(line), "D:%s G:%s", diameter, grade);
        drawLine(2, line);

        const char* maturity = classification.valid ? maturityLabel(classification.maturity) : kMissing;
        const char* category = classification.valid ? sizeLabel(classification.size) : kMissing;
        std::snprintf(line, sizeof(line), "C:%s U:%s", maturity, category);
        drawLine(3, line);

        const char* angle = formatValue(value, "%+.1fdeg", record.servoS2AngleDeg);
        std::snprintf(line, sizeof(line), "S1:%s S2:%s", record.gateReleased ? "lepas" : "belum", angle);
        drawLine(4, line);

        // Two uint32_t counters can take all 21 columns, including the separator.
        drawLine(5, "W1 W2 / W3 INVALID");
        std::snprintf(
            line, sizeof(line),
            "%lu %lu", static_cast<unsigned long>(counters.mentahCount),
            static_cast<unsigned long>(counters.setengahMatangCount)
        );
        drawLine(6, line);

        std::snprintf(
            line, sizeof(line),
            "%lu %lu", static_cast<unsigned long>(counters.matangCount),
            static_cast<unsigned long>(counters.invalidCount)
        );
        drawLine(7, line);
    }

    void Display::markBusDegraded() {
        initialized_ = false;
        degraded_ = everInitialized_;
        flushActive_ = false;
        addressWindowPrepared_ = false;
        recoveryStep_ = 0u;
        recoveryTimerArmed_ = false;
        recoveryBackoffMs_ = kRecoveryInitialBackoffMs;
    }

    DisplayError Display::begin() {
        initialized_ = false;
        degraded_ = false;
        recoveryStep_ = 0u;
        recoveryTimerArmed_ = false;
        recoveryBackoffMs_ = kRecoveryInitialBackoffMs;
        dirtyChunkMask_ = 0u;
        flushActive_ = false;
        preempted_ = false;
        addressWindowPrepared_ = false;
        preparedChunkIdx_ = 0u;
        chunksSentThisFrame_ = 0u;
        if (!Wire.begin(Pins::kI2cSda, Pins::kI2cScl, HardwareConfig::kI2cClockHz)) {
            return DisplayError::RenderFailed;
        }

        const uint8_t status = probe();
        if (status != kWireOk) {
            return status == kWireAddressNack ? DisplayError::DeviceNotFound : DisplayError::RenderFailed;
        }

        // The caller owns Wire lifecycle, and this board has no reset pin.
        auto& screen = displayDevice();
        if (!screen.begin(SSD1306_SWITCHCAPVCC, HardwareConfig::kOledI2cAddress, false, false)) {
            return DisplayError::RenderFailed;
        }

        screen.clearDisplay();
        screen.setTextSize(1);
        screen.setTextColor(SSD1306_WHITE);
        screen.setTextWrap(false);
        screen.display();
        syncShadowAfterFullFlush();
        ++frameSequence_;
        completedFrameSequence_ = frameSequence_;
        everInitialized_ = true;
        initialized_ = true;
        degraded_ = false;

        return DisplayError::Ok;
    }

    DisplayError Display::prepareFrame(bool isOnline) {
        if (!initialized_) {
            return DisplayError::NotInitialized;
        }

        if (probe() != kWireOk) {
            markBusDegraded();
            ++busErrorCount_;
            return DisplayError::RenderFailed;
        }

        displayDevice().clearDisplay();
        drawLine(0, isOnline ? "[ONLINE]" : "[OFFLINE]");
        return DisplayError::Ok;
    }

    DisplayError Display::showStatus(const char* title, const char* detail, bool isOnline) {
        const auto result = prepareFrame(isOnline);
        if (result != DisplayError::Ok) {
            return result;
        }

        drawStatusText(1, 2, title);
        drawStatusText(2, kRows, detail);
        displayDevice().display();
        syncShadowAfterFullFlush();
        ++frameSequence_;
        completedFrameSequence_ = frameSequence_;
        ++framesCompleted_;
        return DisplayError::Ok;
    }

    DisplayError Display::showSortingSummary(
        const models::SortingRecord& record,
        const SortingCountersSnapshot& counters, bool isOnline
    ) {
        if (!initialized_) {
            return DisplayError::NotInitialized;
        }
        if (probe() != kWireOk) {
            markBusDegraded();
            ++busErrorCount_;
            return DisplayError::RenderFailed;
        }

        renderSortingSummaryIntoBuffer(record, counters, isOnline);
        displayDevice().display();
        syncShadowAfterFullFlush();
        ++frameSequence_;
        completedFrameSequence_ = frameSequence_;
        ++framesCompleted_;
        return DisplayError::Ok;
    }

    DisplayError Display::stageStatusFrame(const char* title, const char* detail, bool isOnline) {
        if (!initialized_) {
            return DisplayError::NotInitialized;
        }
        renderStatusIntoBuffer(title, detail, isOnline);
        recomputeDirtyMask();
        ++frameSequence_;
        chunksSentThisFrame_ = 0u;
        preempted_ = false;
        addressWindowPrepared_ = false;
        preparedChunkIdx_ = 0u;
        flushActive_ = (dirtyChunkMask_ != 0u);
        if (!flushActive_) {
            completedFrameSequence_ = frameSequence_;
        }
        return DisplayError::Ok;
    }

    DisplayError Display::stageSortingSummaryFrame(
        const models::SortingRecord& record,
        const SortingCountersSnapshot& counters,
        bool isOnline
    ) {
        if (!initialized_) {
            return DisplayError::NotInitialized;
        }
        renderSortingSummaryIntoBuffer(record, counters, isOnline);
        recomputeDirtyMask();
        ++frameSequence_;
        chunksSentThisFrame_ = 0u;
        preempted_ = false;
        addressWindowPrepared_ = false;
        preparedChunkIdx_ = 0u;
        flushActive_ = (dirtyChunkMask_ != 0u);
        if (!flushActive_) {
            completedFrameSequence_ = frameSequence_;
        }
        return DisplayError::Ok;
    }

    DisplayError Display::stepIncrementalFlush(
        bool sensorBusIdle,
        bool& outChunkSent,
        bool& outFrameCompleted,
        const DisplayClockPort* optionalClock
    ) {
        outChunkSent = false;
        outFrameCompleted = false;
        if (!initialized_) {
            return DisplayError::NotInitialized;
        }
        if (dirtyChunkMask_ == 0u) {
            flushActive_ = false;
            preempted_ = false;
            addressWindowPrepared_ = false;
            return DisplayError::Ok;
        }
        if (!sensorBusIdle) {
            // Strict STD-I2C-01 / Option A preemption: ZERO Wire traffic when sensor bus is not idle.
            // Invalidate any half-prepared GDDRAM address window so resume always re-issues addressing
            // after TCS34725 finishes using the shared I2C bus.
            addressWindowPrepared_ = false;
            if (!preempted_) {
                preempted_ = true;
                ++preemptCount_;
            }
            return DisplayError::Ok;
        }

        preempted_ = false;
        flushActive_ = true;

        const uint8_t* buf = displayDevice().getBuffer();
        if (buf == nullptr) {
            markBusDegraded();
            ++busErrorCount_;
            return DisplayError::RenderFailed;
        }

        uint8_t chunkIdx = 0u;
        while (chunkIdx < kTotalChunks && ((dirtyChunkMask_ & (uint64_t{1} << chunkIdx)) == 0u)) {
            ++chunkIdx;
        }
        if (chunkIdx >= kTotalChunks) {
            dirtyChunkMask_ = 0u;
            flushActive_ = false;
            addressWindowPrepared_ = false;
            return DisplayError::Ok;
        }

        const uint8_t page = static_cast<uint8_t>(chunkIdx / kChunksPerPage);
        const uint8_t colStart = static_cast<uint8_t>((chunkIdx % kChunksPerPage) * kIncrementalChunkBytes);
        const uint8_t colEnd = static_cast<uint8_t>(colStart + kIncrementalChunkBytes - 1u);
        const std::size_t baseOffset = static_cast<std::size_t>(page) * 128u + colStart;

        const uint32_t startedUs = readNowUs(optionalClock);
        bool ok = false;

        if (!addressWindowPrepared_ || preparedChunkIdx_ != chunkIdx) {
            // Slot A (1 Wire transaction only: 8 B on wire ~0.72 ms @ 100 kHz, bounded 2 ms timeout).
            // Splits addressing from 16 B data so cumulative single-slot blocking budget stays < 4 ms.
            {
                ScopedWireTimeout timeoutGuard(kIncrementalAddrWireTimeoutMs);
                Wire.beginTransmission(HardwareConfig::kOledI2cAddress);
                bool addrWritten = (Wire.write(kSsd1306CtrlCommand) == 1u);
                addrWritten = addrWritten && (Wire.write(kSsd1306CmdPageAddr) == 1u);
                addrWritten = addrWritten && (Wire.write(page) == 1u);
                addrWritten = addrWritten && (Wire.write(page) == 1u);
                addrWritten = addrWritten && (Wire.write(kSsd1306CmdColumnAddr) == 1u);
                addrWritten = addrWritten && (Wire.write(colStart) == 1u);
                addrWritten = addrWritten && (Wire.write(colEnd) == 1u);
                const uint8_t addrStatus = Wire.endTransmission();
                ok = addrWritten && (addrStatus == kWireOk);
            }

            const uint32_t elapsedUs = static_cast<uint32_t>(readNowUs(optionalClock) - startedUs);
            lastChunkDurationUs_ = elapsedUs;
            if (elapsedUs > maxChunkDurationUs_) {
                maxChunkDurationUs_ = elapsedUs;
            }
            if (!ok) {
                // Preserve dirtyChunkMask_ & lastSentBuffer_ intact so failed chunk is never considered sent.
                markBusDegraded();
                ++busErrorCount_;
                return DisplayError::RenderFailed;
            }
            addressWindowPrepared_ = true;
            preparedChunkIdx_ = chunkIdx;
            return DisplayError::Ok;
        }

        // Slot B (1 Wire transaction only: 18 B on wire ~1.62 ms @ 100 kHz, temporary 3 ms timeout
        // restored unconditionally on exit via RAII ScopedWireTimeout).
        {
            ScopedWireTimeout timeoutGuard(kIncrementalDataWireTimeoutMs);
            Wire.beginTransmission(HardwareConfig::kOledI2cAddress);
            bool dataWritten = (Wire.write(kSsd1306CtrlData) == 1u);
            for (uint8_t i = 0u; i < kIncrementalChunkBytes && dataWritten; ++i) {
                dataWritten = (Wire.write(buf[baseOffset + i]) == 1u);
            }
            const uint8_t dataStatus = Wire.endTransmission();
            ok = dataWritten && (dataStatus == kWireOk);
        }

        addressWindowPrepared_ = false;
        const uint32_t elapsedUs = static_cast<uint32_t>(readNowUs(optionalClock) - startedUs);
        lastChunkDurationUs_ = elapsedUs;
        if (elapsedUs > maxChunkDurationUs_) {
            maxChunkDurationUs_ = elapsedUs;
        }

        if (!ok) {
            // Preserve dirtyChunkMask_ & lastSentBuffer_ intact so failed chunk is never considered sent.
            markBusDegraded();
            ++busErrorCount_;
            return DisplayError::RenderFailed;
        }

        std::memcpy(lastSentBuffer_ + baseOffset, buf + baseOffset, kIncrementalChunkBytes);
        dirtyChunkMask_ &= ~(uint64_t{1} << chunkIdx);
        ++chunksSentThisFrame_;
        ++totalChunksSent_;
        outChunkSent = true;

        if (dirtyChunkMask_ == 0u) {
            flushActive_ = false;
            ++framesCompleted_;
            completedFrameSequence_ = frameSequence_;
            outFrameCompleted = true;
        }
        return DisplayError::Ok;
    }

    DisplayError Display::stepRecovery(
        bool sensorBusIdle,
        uint32_t nowMs,
        const DisplayClockPort* optionalClock
    ) {
        if (initialized_) {
            return DisplayError::Ok;
        }
        if (!degraded_) {
            return DisplayError::NotInitialized;
        }
        if (!sensorBusIdle) {
            // Strict STD-I2C-01 / Option A preemption: ZERO Wire traffic while sensor bus is busy.
            recoveryStep_ = 0u;
            if (!preempted_) {
                preempted_ = true;
                ++preemptCount_;
            }
            return DisplayError::NotInitialized;
        }

        preempted_ = false;
        if (!recoveryTimerArmed_) {
            lastRecoveryAnchorMs_ = nowMs;
            recoveryTimerArmed_ = true;
            return DisplayError::NotInitialized;
        }
        if (recoveryStep_ == 0u &&
            static_cast<uint32_t>(nowMs - lastRecoveryAnchorMs_) < recoveryBackoffMs_) {
            return DisplayError::NotInitialized;
        }

        const auto advanceBackoffOnFailure = [&]() {
            ++busErrorCount_;
            recoveryStep_ = 0u;
            lastRecoveryAnchorMs_ = nowMs;
            if (recoveryBackoffMs_ >= kRecoveryMaxBackoffMs / 2u) {
                recoveryBackoffMs_ = kRecoveryMaxBackoffMs;
            } else {
                recoveryBackoffMs_ *= 2u;
            }
        };

        const auto writeCmdPacket = [](const uint8_t* bytes, std::size_t len) -> bool {
            ScopedWireTimeout timeoutGuard(kIncrementalAddrWireTimeoutMs);
            Wire.beginTransmission(HardwareConfig::kOledI2cAddress);
            bool written = (Wire.write(kSsd1306CtrlCommand) == 1u);
            for (std::size_t i = 0u; i < len && written; ++i) {
                written = (Wire.write(bytes[i]) == 1u);
            }
            const uint8_t status = Wire.endTransmission();
            return written && (status == kWireOk);
        };

        const uint32_t startedUs = readNowUs(optionalClock);
        bool ok = false;

        if (recoveryStep_ == 0u) {
            ++recoveryAttempts_;
            {
                ScopedWireTimeout timeoutGuard(kIncrementalAddrWireTimeoutMs);
                ok = (probe() == kWireOk);
            }
            const uint32_t elapsedUs = static_cast<uint32_t>(readNowUs(optionalClock) - startedUs);
            lastChunkDurationUs_ = elapsedUs;
            if (elapsedUs > maxChunkDurationUs_) {
                maxChunkDurationUs_ = elapsedUs;
            }
            if (!ok) {
                advanceBackoffOnFailure();
                return DisplayError::RenderFailed;
            }
            recoveryStep_ = 1u;
            return DisplayError::NotInitialized;
        }

        if (recoveryStep_ == 1u) {
            // Bounded SSD1306 core init slice 1 (13 B + addr = 14 B on wire ~1.26 ms @ 100 kHz).
            static constexpr uint8_t kInitSlice1[] = {
                0xAEu,        // Display OFF
                0xD5u, 0x80u, // Clock divide ratio / oscillator freq
                0xA8u, 0x3Fu, // Multiplex ratio 1/64
                0xD3u, 0x00u, // Display offset 0
                0x40u,        // Start line 0
                0x8Du, 0x14u, // Charge pump ON (SSD1306_SWITCHCAPVCC)
                0x20u, 0x00u, // Horizontal addressing mode
            };
            ok = writeCmdPacket(kInitSlice1, sizeof(kInitSlice1));
            const uint32_t elapsedUs = static_cast<uint32_t>(readNowUs(optionalClock) - startedUs);
            lastChunkDurationUs_ = elapsedUs;
            if (elapsedUs > maxChunkDurationUs_) {
                maxChunkDurationUs_ = elapsedUs;
            }
            if (!ok) {
                advanceBackoffOnFailure();
                return DisplayError::RenderFailed;
            }
            recoveryStep_ = 2u;
            return DisplayError::NotInitialized;
        }

        // Bounded SSD1306 core init slice 2 (14 B + addr = 15 B on wire ~1.35 ms @ 100 kHz).
        // ZERO full 1024 B framebuffer dump: marks all 64 chunks dirty for Alt-O1 incremental repaint!
        static constexpr uint8_t kInitSlice2[] = {
            0xA1u,        // Segment remap
            0xC8u,        // COM output scan direction (remapped)
            0xDAu, 0x12u, // COM pins hardware config (128x64)
            0x81u, 0xCFu, // Contrast control
            0xD9u, 0xF1u, // Pre-charge period
            0xDBu, 0x40u, // VCOMH deselect level
            0xA4u,        // Entire display ON (resume RAM content)
            0xA6u,        // Normal display (non-inverted)
            0xAFu,        // Display ON
        };
        ok = writeCmdPacket(kInitSlice2, sizeof(kInitSlice2));
        const uint32_t elapsedUs = static_cast<uint32_t>(readNowUs(optionalClock) - startedUs);
        lastChunkDurationUs_ = elapsedUs;
        if (elapsedUs > maxChunkDurationUs_) {
            maxChunkDurationUs_ = elapsedUs;
        }
        if (!ok) {
            advanceBackoffOnFailure();
            return DisplayError::RenderFailed;
        }

        initialized_ = true;
        degraded_ = false;
        recoveryStep_ = 0u;
        recoveryTimerArmed_ = false;
        recoveryBackoffMs_ = kRecoveryInitialBackoffMs;
        ++recoverySuccesses_;
        addressWindowPrepared_ = false;
        preparedChunkIdx_ = 0u;
        chunksSentThisFrame_ = 0u;
        dirtyChunkMask_ = ~uint64_t{0};
        flushActive_ = true;
        ++frameSequence_;
        return DisplayError::Ok;
    }

    IncrementalFlushStats Display::incrementalStats() const {
        IncrementalFlushStats s{};
        s.active = flushActive_;
        s.pending = (dirtyChunkMask_ != 0u);
        s.preempted = preempted_;
        s.dirtyChunkCount = countBits64(dirtyChunkMask_);
        s.chunksSentThisFrame = chunksSentThisFrame_;
        s.totalChunksSent = totalChunksSent_;
        s.framesCompleted = framesCompleted_;
        s.preemptCount = preemptCount_;
        s.busErrorCount = busErrorCount_;
        s.lastChunkDurationUs = lastChunkDurationUs_;
        s.maxChunkDurationUs = maxChunkDurationUs_;
        s.frameSequence = frameSequence_;
        s.completedFrameSequence = completedFrameSequence_;
        s.degraded = degraded_;
        s.recoveryAttempts = recoveryAttempts_;
        s.recoverySuccesses = recoverySuccesses_;
        return s;
    }
}  // namespace orange_sorter::hardware
