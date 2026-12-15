#include "hardware/ColorSensor.hpp"

#include <Arduino.h>
#include <Wire.h>
#include <array>
#include <limits>
#include <cstddef>

#include "config/HardwareConfig.hpp"
#include "config/Pins.hpp"
#include "config/SystemConfig.hpp"
#include "detail/SamplingTime.hpp"

namespace orange_sorter::hardware {
    namespace {
        using config::HardwareConfig;
        using config::Pins;
        using config::SystemConfig;
        using models::ColorReading;

        constexpr uint8_t kAddress = HardwareConfig::kTcs34725I2cAddress;

        // TCS3472 command bit and register map.
        constexpr uint8_t kCommand = 0x80;
        constexpr uint8_t kAutoIncrement = 0x20;
        constexpr uint8_t kRegEnable = 0x00;
        constexpr uint8_t kRegAtime = 0x01;
        constexpr uint8_t kRegControl = 0x0F;
        constexpr uint8_t kRegId = 0x12;
        constexpr uint8_t kRegStatus = 0x13;
        constexpr uint8_t kRegClearLow = 0x14;
        constexpr uint8_t kRegRedLow = 0x16;
        constexpr uint8_t kRegGreenLow = 0x18;
        constexpr uint8_t kRegBlueLow = 0x1A;
        constexpr uint8_t kExpectedId = 0x44;
        constexpr uint8_t kPowerOn = 0x01;
        constexpr uint8_t kAdcEnable = 0x02;
        constexpr uint8_t kAdcValid = 0x01;
        constexpr uint32_t kPowerOnWaitUs = 3000u;

        // CONTROL encodes gain as an index in the order given by the datasheet.
        constexpr uint8_t kInvalidGainCode = 0xFF;
        constexpr uint8_t gainCode(uint8_t gainX) {
            constexpr uint8_t gainsX[] = {1, 4, 16, 60};

            for (uint8_t index = 0; index < sizeof(gainsX); ++index) {
                if (gainsX[index] == gainX) {
                    return index;
                }
            }

            return kInvalidGainCode;
        }

        constexpr uint8_t kGainCode = gainCode(HardwareConfig::kTcs34725NominalGainX);

        static_assert(kGainCode != kInvalidGainCode, "Unsupported TCS34725 gain");

        constexpr uint8_t kRunningEnable = kPowerOn | kAdcEnable;
        constexpr uint32_t kIntegrationSteps = HardwareConfig::tcsIntegrationSteps(HardwareConfig::kTcs34725NominalAtime);
        constexpr uint16_t kClippingLimit = HardwareConfig::tcsDigitalClippingLimit(HardwareConfig::kTcs34725NominalAtime);
        // TCS3472 Fig. 9 extrema at the stated test conditions, plus one RGBC Init
        // step in the first-conversion upper bound (Fig. 20). Bench confirmation pending.
        constexpr uint32_t kStepMinUs = 2270;
        constexpr uint32_t kStepMaxUs = 2560;
        constexpr uint32_t kFirstReadyUs = (kIntegrationSteps + 1) * kStepMaxUs;
        constexpr uint32_t kNextEarliestUs = 2 * kIntegrationSteps * kStepMinUs;
        static_assert(kFirstReadyUs < kNextEarliestUs, "ATIME must allow a fresh exposure window");

        constexpr std::array<uint16_t ColorReading::*, 4> kCountFields{
            &ColorReading::clear, &ColorReading::red, &ColorReading::green, &ColorReading::blue,
        };

        constexpr std::array<uint8_t, kCountFields.size()> kChannelRegs{
            kRegClearLow, kRegRedLow, kRegGreenLow, kRegBlueLow,
        };

        static_assert(UINT32_MAX / std::numeric_limits<uint16_t>::max() >= SystemConfig::kColorSampleCount);

        bool accumulate(const ColorReading& sample, std::array<uint32_t, kCountFields.size()>& totals) {
            for (std::size_t i = 0; i < kCountFields.size(); ++i) {
                const uint16_t count = sample.*kCountFields[i];
                if (count >= kClippingLimit) {
                    return false;
                }
                totals[i] += count;
            }
            return true;
        }

        ColorReading averaged(
            const ColorReading& last, 
            const std::array<uint32_t, kCountFields.size()>& totals,
            uint8_t count
        ) {
            ColorReading result{};
            for (std::size_t i = 0; i < kCountFields.size(); ++i) {
                result.*kCountFields[i] = static_cast<uint16_t>((totals[i] + count / 2) / count);
            }

            result.capturedAtMs = last.capturedAtMs;
            result.valid = true;
            return result;
        }

        bool batchExpired(uint32_t startedUs) {
            return detail::elapsedUs(startedUs) >= SystemConfig::kColorBatchBudgetUs;
        }

        constexpr uint8_t kWireOk = 0;
        constexpr uint8_t kWireAddressNack = 2;

        uint8_t probe() {
            Wire.beginTransmission(kAddress);
            return Wire.endTransmission();
        }

        bool writeRegister(uint8_t reg, uint8_t value) {
            Wire.beginTransmission(kAddress);
            const bool queued = Wire.write(kCommand | reg) == 1 && Wire.write(value) == 1;
            const uint8_t result = Wire.endTransmission();
            return queued && result == kWireOk;
        }

        bool readRegisters(uint8_t command, uint8_t* bytes, std::size_t count) {
            Wire.beginTransmission(kAddress);
            if (Wire.write(kCommand | command) != 1) {
                Wire.endTransmission();
                return false;
            }

            if (Wire.endTransmission(false) != kWireOk || Wire.requestFrom(kAddress, count, true) != count) {
                return false;
            }

            for (std::size_t index = 0; index < count; ++index) {
                const int byte = Wire.read();
                if (byte < 0) {
                    return false;
                }
                bytes[index] = static_cast<uint8_t>(byte);
            }

            return true;
        }

        bool readWord(uint8_t lowReg, uint16_t& value) {
            uint8_t bytes[2];
            if (!readRegisters(kAutoIncrement | lowReg, bytes, sizeof(bytes))) {
                return false;
            }

            value = static_cast<uint16_t>(bytes[0] | (static_cast<uint16_t>(bytes[1]) << 8));
            return true;
        }

    }  // namespace

    ColorSensorError ColorSensor::begin() {
        if (batchActive()) {
            return ColorSensorError::ReadFailed;
        }

        initialized_ = false;
        batchStatus_ = ColorSensorError::Ok;
        if (!Wire.begin(Pins::kI2cSda, Pins::kI2cScl, HardwareConfig::kI2cClockHz)) {
            return ColorSensorError::ReadFailed;
        }

        const uint8_t response = probe();
        if (response == kWireAddressNack) {
            return ColorSensorError::DeviceNotFound;
        }

        if (response != kWireOk) {
            return ColorSensorError::ReadFailed;
        }

        uint8_t id = 0;
        if (!readRegisters(kRegId, &id, sizeof(id))) {
            return ColorSensorError::ReadFailed;
        }

        if (id != kExpectedId) {
            return ColorSensorError::DeviceNotFound;
        }

        // Disable conversions while applying settings, including on reinitialization.
        if (!writeRegister(kRegEnable, kPowerOn)) {
            return ColorSensorError::ReadFailed;
        }

        delayMicroseconds(kPowerOnWaitUs);
        if (!writeRegister(kRegAtime, HardwareConfig::kTcs34725NominalAtime) ||
            !writeRegister(kRegControl, kGainCode) ||
            !writeRegister(kRegEnable, kPowerOn | kAdcEnable)) {
            return ColorSensorError::ReadFailed;
        }

        initialized_ = true;
        batchCleanupFailed_ = false;
        return ColorSensorError::Ok;
    }

    bool ColorSensor::isReady() const {
        return !batchActive() && initialized_ && probe() == kWireOk;
    }

    ColorSensorError ColorSensor::readRaw(models::ColorReading& outReading) {
        outReading = {};
        if (batchActive()) {
            return ColorSensorError::ReadFailed;
        }

        if (!initialized_) {
            return ColorSensorError::NotInitialized;
        }

        uint8_t status = 0;
        if (!readRegisters(kRegStatus, &status, sizeof(status))) {
            initialized_ = false;
            return ColorSensorError::ReadFailed;
        }

        if ((status & kAdcValid) == 0) {
            return ColorSensorError::ReadFailed;
        }

        // Each low-byte read shadows its own high byte. The four transactions can
        // straddle a conversion boundary, and AVALID does not imply a fresh exposure.
        models::ColorReading sample{};
        if (!readWord(kRegClearLow, sample.clear) || !readWord(kRegRedLow, sample.red) ||
            !readWord(kRegGreenLow, sample.green) || !readWord(kRegBlueLow, sample.blue)) {
            initialized_ = false;
            return ColorSensorError::ReadFailed;
        }

        if (sample.clear >= kClippingLimit) {
            return ColorSensorError::Saturated;
        }

        sample.valid = true;
        sample.capturedAtMs = millis();
        outReading = sample;
        return ColorSensorError::Ok;
    }

    ColorSensorError ColorSensor::waitReadyAndReadRaw(models::ColorReading& outReading, uint32_t maxWaitUs) {
        outReading = {};
        if (batchActive()) {
            return ColorSensorError::ReadFailed;
        }
        if (!initialized_) {
            return ColorSensorError::NotInitialized;
        }

        const uint32_t startedUs = micros();
        constexpr uint32_t kPollStepUs = 2'000u;
        for (;;) {
            uint8_t status = 0;
            if (!readRegisters(kRegStatus, &status, sizeof(status))) {
                initialized_ = false;
                return ColorSensorError::ReadFailed;
            }
            if ((status & kAdcValid) != 0) {
                return readRaw(outReading);
            }
            const uint32_t elapsed = detail::elapsedUs(startedUs);
            if (elapsed >= maxWaitUs) {
                // Keep initialized_ true: sensor ACKed cleanly, initial exposure simply not ready yet.
                return ColorSensorError::ReadFailed;
            }
            const uint32_t remaining = maxWaitUs - elapsed;
            const uint32_t step = remaining < kPollStepUs ? remaining : kPollStepUs;
            if (!detail::waitAtLeastUs(step)) {
                return ColorSensorError::ReadFailed;
            }
        }
    }

    ColorSensorError ColorSensor::readFreshSample(uint32_t batchStartedUs, ColorReading& sample) {
        if (batchExpired(batchStartedUs)) {
            return ColorSensorError::ReadFailed;
        }

        if (!writeRegister(kRegEnable, kPowerOn)) {
            initialized_ = false;
            return ColorSensorError::ReadFailed;
        }

        if (batchExpired(batchStartedUs) || !detail::waitAtLeastUs(kFirstReadyUs) || batchExpired(batchStartedUs)) {
            return ColorSensorError::ReadFailed;
        }

        uint8_t enable = 0;
        uint8_t status = 0;
        if (!readRegisters(kRegEnable, &enable, 1) || enable != kPowerOn) {
            initialized_ = false;
            return ColorSensorError::ReadFailed;
        }

        if (batchExpired(batchStartedUs)) {
            return ColorSensorError::ReadFailed;
        }

        if (!readRegisters(kRegStatus, &status, 1)) {
            initialized_ = false;
            return ColorSensorError::ReadFailed;
        }

        if ((status & kAdcValid) != 0 || batchExpired(batchStartedUs)) {
            return ColorSensorError::ReadFailed;
        }

        // Separate the two clock anchors because the register takes effect
        // somewhere during the ENABLE transaction.
        const uint32_t beforeEnableUs = micros();
        if (!writeRegister(kRegEnable, kRunningEnable)) {
            initialized_ = false;
            return ColorSensorError::ReadFailed;
        }

        if (batchExpired(batchStartedUs) || !detail::waitAtLeastUs(kFirstReadyUs) ||
            batchExpired(batchStartedUs) || detail::elapsedUs(beforeEnableUs) >= kNextEarliestUs) {
            return ColorSensorError::ReadFailed;
        }

        const auto result = readRaw(sample);
        if (batchExpired(batchStartedUs) || detail::elapsedUs(beforeEnableUs) >= kNextEarliestUs) {
            return ColorSensorError::ReadFailed;
        }
        return result;
    }

    ColorSensorError ColorSensor::readAveraged(uint8_t sampleCount, ColorReading& outReading) {
        outReading = {};
        if (batchActive()) {
            return ColorSensorError::ReadFailed;
        }

        if (!initialized_) {
            return ColorSensorError::NotInitialized;
        }

        if (sampleCount == 0 || sampleCount > SystemConfig::kColorSampleCount) {
            return ColorSensorError::ReadFailed;
        }

        const uint32_t batchStartedUs = micros();
        const auto matchesRegister = [&](uint8_t reg, uint8_t expected) {
            if (batchExpired(batchStartedUs)) {
                return false;
            }

            uint8_t actual = 0;
            if (!readRegisters(reg, &actual, 1) || actual != expected) {
                initialized_ = false;
                return false;
            }

            return true;
        };

        if (!matchesRegister(kRegAtime, HardwareConfig::kTcs34725NominalAtime) ||
            !matchesRegister(kRegControl, kGainCode) || !matchesRegister(kRegEnable, kRunningEnable) ||
            batchExpired(batchStartedUs)) {
            return ColorSensorError::ReadFailed;
        }

        std::array<uint32_t, kCountFields.size()> totals{};
        ColorReading sample{};
        auto result = ColorSensorError::Ok;
        for (uint8_t i = 0; i < sampleCount; ++i) {
            result = readFreshSample(batchStartedUs, sample);
            if (result != ColorSensorError::Ok) {
                break;
            }

            if (!accumulate(sample, totals)) {
                result = ColorSensorError::Saturated;
                break;
            }
        }

        uint8_t restoredEnable = 0;
        if (!writeRegister(kRegEnable, kRunningEnable) ||
            !readRegisters(kRegEnable, &restoredEnable, 1) || restoredEnable != kRunningEnable) {
            initialized_ = false;
            return ColorSensorError::ReadFailed;
        }

        if (batchExpired(batchStartedUs)) {
            return ColorSensorError::ReadFailed;
        }

        if (result != ColorSensorError::Ok) {
            return result;
        }

        outReading = averaged(sample, totals, sampleCount);
        return ColorSensorError::Ok;
    }

    ColorSensorError ColorSensor::startAveraged(uint8_t sampleCount) {
        if (batchActive() || sampleCount == 0 || sampleCount > SystemConfig::kColorSampleCount) {
            return ColorSensorError::ReadFailed;
        }
        
        if (!initialized_) {
            return ColorSensorError::NotInitialized;
        }

        startedUs_ = micros();
        requested_ = sampleCount;
        captured_ = 0;
        totals_ = {};
        batchStatus_ = ColorSensorError::Ok;
        lastWireStep_.reset();
        batchPhase_ = BatchPhase::CheckAtime;
        return ColorSensorError::Ok;
    }

    std::optional<ColorSensorError> ColorSensor::failBatch(ColorSensorError status) {
        batchStatus_ = status;
        batchPhase_ = dirty_ ? BatchPhase::Restore : BatchPhase::Idle;
        return dirty_ ? std::nullopt : std::optional{status};
    }

    void ColorSensor::cancelAveraged() {
        if (batchActive()) {
            if (batchStatus_ == ColorSensorError::Ok) {
                batchStatus_ = ColorSensorError::ReadFailed;
            }

            if (batchPhase_ != BatchPhase::Restore && batchPhase_ != BatchPhase::VerifyRestore) {
                failBatch(batchStatus_);
            }
        }
    }

    void ColorSensor::abandonAveraged() {
        batchCleanupFailed_ = batchCleanupFailed_ || dirty_;
        initialized_ = initialized_ && !dirty_;
        dirty_ = false;
        batchPhase_ = BatchPhase::Idle;
    }

    std::optional<ColorSensorError> ColorSensor::pollAveraged(ColorReading& out) {
        out = {};
        lastWireStep_.reset();
        if (!batchActive()) {
            return ColorSensorError::ReadFailed;
        }

        const bool restoring = batchPhase_ == BatchPhase::Restore || batchPhase_ == BatchPhase::VerifyRestore;
        if (!restoring && batchExpired(startedUs_)) {
            return failBatch(ColorSensorError::ReadFailed);
        }

        const auto write = [&](uint8_t reg, uint8_t value) {
            const uint32_t start = micros();
            const bool ok = writeRegister(reg, value);
            lastWireStep_ = WireStep{start, static_cast<uint32_t>(micros()), reg, true, ok, restoring};
            initialized_ = initialized_ && ok;
            return ok;
        };

        const auto read = [&](uint8_t reg, uint8_t& value) {
            const uint32_t start = micros();
            const bool ok = readRegisters(reg, &value, 1);
            const uint32_t end = micros();

            lastWireStep_ = WireStep{
                start, end, reg, false, ok, restoring,
                batchPhase_ == BatchPhase::CheckFresh ? end - beforeEnableUs_ : 0
            };

            initialized_ = initialized_ && ok;
            return ok;
        };

        const auto require = [&](uint8_t reg, uint8_t expected) {
            uint8_t value = 0;
            const bool ok = read(reg, value) && value == expected;
            initialized_ = initialized_ && ok;
            return ok;
        };

        bool ok = true;

        switch (batchPhase_) {
            case BatchPhase::CheckAtime:
                ok = require(kRegAtime, HardwareConfig::kTcs34725NominalAtime);
                batchPhase_ = BatchPhase::CheckGain;
                break;

            case BatchPhase::CheckGain:
                ok = require(kRegControl, kGainCode);
                batchPhase_ = BatchPhase::CheckRunning;
                break;

            case BatchPhase::CheckRunning:
                ok = require(kRegEnable, kRunningEnable);
                batchPhase_ = BatchPhase::Disable;
                break;

            case BatchPhase::Disable:
                dirty_ = true;
                ok = write(kRegEnable, kPowerOn);
                readyFromUs_ = micros();
                batchPhase_ = BatchPhase::CheckDisabled;
                break;

            case BatchPhase::CheckDisabled:
                if (detail::elapsedUs(readyFromUs_) < kFirstReadyUs) {
                    return std::nullopt;
                }

                ok = require(kRegEnable, kPowerOn);
                batchPhase_ = BatchPhase::CheckStale;
                break;

            case BatchPhase::CheckStale: {
                uint8_t status = 0;
                ok = read(kRegStatus, status) && (status & kAdcValid) == 0;
                batchPhase_ = BatchPhase::Enable;
                break;
            }

            case BatchPhase::Enable:
                beforeEnableUs_ = micros();
                ok = write(kRegEnable, kRunningEnable);
                readyFromUs_ = micros();
                batchPhase_ = BatchPhase::CheckFresh;
                break;

            case BatchPhase::CheckFresh: {
                if (detail::elapsedUs(beforeEnableUs_) >= kNextEarliestUs) {
                    return failBatch(ColorSensorError::ReadFailed);
                }

                if (detail::elapsedUs(readyFromUs_) < kFirstReadyUs) {
                    return std::nullopt;
                }

                uint8_t status = 0;
                ok = read(kRegStatus, status) && (status & kAdcValid) != 0;
                sample_ = {};
                channel_ = 0;
                batchPhase_ = BatchPhase::ReadChannel;
                break;
            }

            case BatchPhase::ReadChannel: {
                const uint32_t start = micros();
                if (start - beforeEnableUs_ >= kNextEarliestUs) {
                    return failBatch(ColorSensorError::ReadFailed);
                }

                const uint8_t reg = kChannelRegs[channel_];
                const bool transferred = readWord(reg, sample_.*kCountFields[channel_]);
                const uint32_t end = micros();
                lastWireStep_ = WireStep{start, end, reg, false, transferred, false, end - beforeEnableUs_};
                initialized_ = initialized_ && transferred;

                if (!transferred || end - beforeEnableUs_ >= kNextEarliestUs || batchExpired(startedUs_)) {
                    return failBatch(ColorSensorError::ReadFailed);
                }

                if (++channel_ == kCountFields.size()) {
                    sample_.capturedAtMs = millis();
                    if (!accumulate(sample_, totals_)) {
                        return failBatch(ColorSensorError::Saturated);
                    }
                    batchPhase_ = ++captured_ == requested_ ? BatchPhase::Restore : BatchPhase::Disable;
                }
                break;
            }

            case BatchPhase::Restore:
                if (!write(kRegEnable, kRunningEnable)) {
                    abandonAveraged();
                    return ColorSensorError::ReadFailed;
                }

                batchPhase_ = BatchPhase::VerifyRestore;
                return std::nullopt;

            case BatchPhase::VerifyRestore: {
                const bool restored = require(kRegEnable, kRunningEnable);
                batchCleanupFailed_ = batchCleanupFailed_ || !restored;
                dirty_ = false;

                batchPhase_ = BatchPhase::Idle;
                if (!restored || batchExpired(startedUs_)) {
                    return ColorSensorError::ReadFailed;
                }

                if (batchStatus_ == ColorSensorError::Ok) {
                    out = averaged(sample_, totals_, requested_);
                }

                return batchStatus_;
            }

            case BatchPhase::Idle:
                return ColorSensorError::ReadFailed;
        }

        return ok ? std::nullopt : failBatch(ColorSensorError::ReadFailed);
    }
}  // namespace orange_sorter::hardware
