# Stage 5A — Source lengkap untuk review

12 Desember 2026 WIB · Salinan review. Source aktif dan perubahan berikutnya berada di path yang ditautkan. Status menunggu review Doni.

Konfigurasi aktif tersedia di [HardwareConfig.hpp](../../code_hardware/include/config/HardwareConfig.hpp) dan [SystemConfig.hpp](../../code_hardware/include/config/SystemConfig.hpp). Tes dan model perangkat ada pada [suite kalibrasi](../../code_hardware/test/native/test_calibration/), [shim Arduino](../../code_hardware/test/native/support/Arduino.h) dan [shim Wire](../../code_hardware/test/native/support/Wire.h).

## `include/hardware/ColorSensor.hpp`

[Source aktif](../../code_hardware/include/hardware/ColorSensor.hpp) · SHA-256 `00b65311a9e6b24110710f18d831cb881c88b40d3b448055837a04f34f0b37d1`

```cpp
#pragma once

#include <cstdint>

#include "models/ColorReading.hpp"

namespace orange_sorter::hardware {

enum class ColorSensorError : uint8_t {
    Ok = 0,
    NotInitialized,
    DeviceNotFound,
    ReadFailed,
    Saturated,
    InvalidCalibration
};

/**
 * @brief Hardware abstraction contract for the TCS34725 RGB+C color sensor.
 *
 * Responsibilities:
 * - Initialize the TCS34725 on the shared I2C bus (0x29).
 * - Provide raw 16-bit RGBC readings without embedding classification rules.
 * - Acquire an averaged batch in counts for independent white/black calibration
 *   (Soal Tahap 2: 10x reading & average).
 *
 * The raw and averaged APIs both return RGBC counts and uptime.
 */
class ColorSensor {
public:
    ColorSensor() = default;

    // Verify device ID and apply nominal exposure settings on the shared I2C bus.
    ColorSensorError begin();

    // Check initialization and I2C presence. A conversion may still be pending.
    bool isReady() const;

    // Fill raw RGBC and uptime on success. Each word is read separately and
    // the four words can span a conversion boundary. Errors clear the output.
    ColorSensorError readRaw(models::ColorReading& outReading);

    // Synchronous, single-owner batch of 1..SystemConfig::kColorSampleCount exposures.
    // The standard measurement uses 10. On any error the output is cleared.
    // Returns averaged counts with uptime of the last sample. Physical timing
    // and AEN/AVALID behavior still require bench validation.
    ColorSensorError readAveraged(uint8_t sampleCount, models::ColorReading& outReading);

private:
    ColorSensorError readFreshSample(uint32_t batchStartedUs, models::ColorReading& sample);

    bool initialized_ = false;
};

}  // namespace orange_sorter::hardware
```

## `src/hardware/ColorSensor.cpp`

[Source aktif](../../code_hardware/src/hardware/ColorSensor.cpp) · SHA-256 `a8253d1bbd73c1d676a926b10230dca7e666b69aa0c8e5b1feb7dec56f5454ae`

```cpp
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
    &ColorReading::red, &ColorReading::green, &ColorReading::blue, &ColorReading::clear,
};
static_assert(UINT32_MAX / std::numeric_limits<uint16_t>::max() >= SystemConfig::kColorSampleCount);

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
    initialized_ = false;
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
    return ColorSensorError::Ok;
}

bool ColorSensor::isReady() const {
    return initialized_ && probe() == kWireOk;
}

ColorSensorError ColorSensor::readRaw(models::ColorReading& outReading) {
    outReading = {};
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
        for (std::size_t channel = 0; channel < totals.size(); ++channel) {
            const uint16_t count = sample.*kCountFields[channel];
            if (count >= kClippingLimit) {
                result = ColorSensorError::Saturated;
                break;
            }
            totals[channel] += count;
        }
        if (result != ColorSensorError::Ok) {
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

    for (std::size_t channel = 0; channel < totals.size(); ++channel) {
        outReading.*kCountFields[channel] = static_cast<uint16_t>((totals[channel] + sampleCount / 2) / sampleCount);
    }
    outReading.capturedAtMs = sample.capturedAtMs;
    outReading.valid = true;
    return ColorSensorError::Ok;
}

}  // namespace orange_sorter::hardware
```

## `include/hardware/SizeSensor.hpp`

[Source aktif](../../code_hardware/include/hardware/SizeSensor.hpp) · SHA-256 `f4bd130ecf573e4f04b20e1e3fd3eec1213bf347d970be9892166738ad197734`

```cpp
#pragma once

#include <cstdint>

#include "calibration/Ec01Diameter.hpp"
#include "models/SizeReading.hpp"

namespace orange_sorter::hardware {

enum class SizeSensorError : uint8_t {
    Ok = 0,
    NotInitialized,
    EchoTimeout,
    OutOfRange,
    BelowDeadZone
};

/**
 * @brief Hardware abstraction contract for the HC-SR04 ultrasonic size sensor.
 *
 * Responsibilities:
 * - Configure TRIG (GPIO 5) and ECHO (GPIO 18 via the approved ECHO divider).
 * - Acquire bounded-timeout raw ultrasonic distance measurements in millimeters (mm).
 * - Estimate fruit diameter from a median distance and an explicit EC-01 profile.
 *
 * Stage 2 provides raw distance. Stage 5 owns calibrated size acquisition.
 */
class SizeSensor {
public:
    SizeSensor() = default;

    // Configure TRIG as OUTPUT and drive it LOW, then configure ECHO as INPUT.
    // This establishes idle after setup. GPIO 5 cold boot requires a bench check.
    SizeSensorError begin();

    // Read one raw distance in mm. All errors clear outDistanceMm to 0.0f.
    // Synchronous nominal budget is 30.012 ms plus overhead and scheduling jitter.
    // The caller schedules non-overlapping pings with a validated start-to-start
    // interval, including after errors. A failed read allows a later retry.
    SizeSensorError readDistanceMm(float& outDistanceMm);

    // No default physical profile is approved. Returns OutOfRange after init without a ping.
    SizeSensorError readSize(models::SizeReading& outReading);
    // Bounded synchronous batch. On success rawDistanceMm is the median of five
    // pings and capturedAtMs is the final ping uptime. Every error clears the output.
    // The caller schedules any subsequent standalone readDistanceMm() after a batch.
    SizeSensorError readSize(const calibration::SizeCalibration& profile, models::SizeReading& outReading);

private:
    bool initialized_ = false;
};

}  // namespace orange_sorter::hardware
```

## `src/hardware/SizeSensor.cpp`

[Source aktif](../../code_hardware/src/hardware/SizeSensor.cpp) · SHA-256 `fc07e94b93842d3240458544fc8fbb02354952eb1739a564de361f725d111e5b`

```cpp
#include "hardware/SizeSensor.hpp"

#include <Arduino.h>

#include <algorithm>
#include <array>

#include "config/HardwareConfig.hpp"
#include "config/Pins.hpp"
#include "config/SystemConfig.hpp"
#include "detail/SamplingTime.hpp"

namespace orange_sorter::hardware {
namespace {

using config::HardwareConfig;
using config::Pins;
using config::SystemConfig;
constexpr uint32_t kTriggerLowUs = 2u;
constexpr uint32_t kRawBudgetUs = kTriggerLowUs + HardwareConfig::kHcSr04TriggerPulseUs +
                                  HardwareConfig::kHcSr04EchoTimeoutUs;
static_assert(SystemConfig::kSizeSampleCount % 2 == 1, "Median requires an odd sample count");
static_assert(SystemConfig::kSizeBatchBudgetUs >
              SystemConfig::kSizeSampleCount * (SystemConfig::kSizePingIdleUs + kRawBudgetUs));

}  // namespace

SizeSensorError SizeSensor::begin() {
    pinMode(Pins::kUltrasonicTrig, OUTPUT);
    digitalWrite(Pins::kUltrasonicTrig, LOW);
    pinMode(Pins::kUltrasonicEcho, INPUT);
    initialized_ = true;
    return SizeSensorError::Ok;
}

SizeSensorError SizeSensor::readDistanceMm(float& outDistanceMm) {
    outDistanceMm = 0.0f;
    if (!initialized_) {
        return SizeSensorError::NotInitialized;
    }

    digitalWrite(Pins::kUltrasonicTrig, LOW);
    delayMicroseconds(kTriggerLowUs);
    digitalWrite(Pins::kUltrasonicTrig, HIGH);
    delayMicroseconds(HardwareConfig::kHcSr04TriggerPulseUs);
    digitalWrite(Pins::kUltrasonicTrig, LOW);

    const unsigned long echoUs =
        pulseIn(Pins::kUltrasonicEcho, HIGH, HardwareConfig::kHcSr04EchoTimeoutUs);
    if (echoUs == 0ul) {
        return SizeSensorError::EchoTimeout;
    }
    if (echoUs > HardwareConfig::kHcSr04EchoTimeoutUs) {
        return SizeSensorError::OutOfRange;
    }

    // ECHO measures the round trip from the transducer to the target and back.
    const float distanceMm = static_cast<float>(echoUs) * HardwareConfig::kSpeedOfSoundMmPerUs / 2.0f;
    if (distanceMm < HardwareConfig::kHcSr04DeadZoneMm) {
        return SizeSensorError::BelowDeadZone;
    }

    outDistanceMm = distanceMm;
    return SizeSensorError::Ok;
}

SizeSensorError SizeSensor::readSize(models::SizeReading& outReading) {
    outReading = {};
    return initialized_ ? SizeSensorError::OutOfRange : SizeSensorError::NotInitialized;
}

SizeSensorError SizeSensor::readSize(const calibration::SizeCalibration& profile, models::SizeReading& outReading) {
    outReading = {};
    if (!initialized_) {
        return SizeSensorError::NotInitialized;
    }
    if (!calibration::isValidSizeCalibration(profile)) {
        return SizeSensorError::OutOfRange;
    }

    const uint32_t batchStartedUs = micros();
    constexpr uint32_t kLatestWaitStartUs =
        SystemConfig::kSizeBatchBudgetUs - (SystemConfig::kSizePingIdleUs + kRawBudgetUs);
    constexpr uint32_t kLatestPingStartUs = SystemConfig::kSizeBatchBudgetUs - kRawBudgetUs;
    std::array<float, SystemConfig::kSizeSampleCount> distancesMm{};
    for (float& distanceMm : distancesMm) {
        // Always wait after entering the batch and after each completed ping.
        // This also protects a new batch immediately following a failed ping.
        if (detail::elapsedUs(batchStartedUs) >= kLatestWaitStartUs ||
            !detail::waitAtLeastUs(SystemConfig::kSizePingIdleUs) ||
            detail::elapsedUs(batchStartedUs) >= kLatestPingStartUs) {
            return SizeSensorError::OutOfRange;
        }
        const auto result = readDistanceMm(distanceMm);
        if (result != SizeSensorError::Ok) {
            return result;
        }
        if (detail::elapsedUs(batchStartedUs) >= SystemConfig::kSizeBatchBudgetUs ||
            !calibration::isRatedDistanceMm(distanceMm)) {
            return SizeSensorError::OutOfRange;
        }
    }

    const uint32_t capturedAtMs = millis();
    const auto inWindow = std::count_if(distancesMm.begin(), distancesMm.end(), [&](float distanceMm) {
        return distanceMm >= profile.dMinMm && distanceMm <= profile.dMaxMm;
    });
    if (inWindow <= SystemConfig::kSizeSampleCount / 2) {
        return SizeSensorError::OutOfRange;
    }
    std::sort(distancesMm.begin(), distancesMm.end());
    const float medianMm = distancesMm[distancesMm.size() / 2];
    float diameterMm = 0.0f;
    if (!calibration::estimateEc01DiameterMm(medianMm, profile, diameterMm) ||
        detail::elapsedUs(batchStartedUs) >= SystemConfig::kSizeBatchBudgetUs) {
        return SizeSensorError::OutOfRange;
    }
    outReading = {medianMm, diameterMm, true, capturedAtMs};
    return SizeSensorError::Ok;
}

}  // namespace orange_sorter::hardware
```

## `src/hardware/detail/SamplingTime.hpp`

[Source aktif](../../code_hardware/src/hardware/detail/SamplingTime.hpp) · SHA-256 `900c878be746d5a1d48e2fae4c30134f2cd2e828e4b4cd086c36a2f56202b7bd`

```cpp
#pragma once

#include <Arduino.h>

#include <cstdint>

namespace orange_sorter::hardware::detail {

inline uint32_t elapsedUs(uint32_t startUs) {
    return static_cast<uint32_t>(micros()) - startUs;
}

inline bool waitAtLeastUs(uint32_t durationUs) {
    constexpr uint32_t kUsPerMs = 1000;
    // Arduino-ESP32 delay yields to the scheduler and can wake within one
    // tick of its requested duration. Keep the fine delay bounded.
    constexpr uint32_t kMaxFineWaitUs = 2 * kUsPerMs;
    const uint32_t startUs = micros();
    delay(durationUs / kUsPerMs);
    const uint32_t sleptUs = elapsedUs(startUs);
    if (sleptUs >= durationUs) {
        return true;
    }
    const uint32_t remainingUs = durationUs - sleptUs;
    if (remainingUs > kMaxFineWaitUs) {
        return false;
    }
    delayMicroseconds(remainingUs);
    return elapsedUs(startUs) >= durationUs;
}

}  // namespace orange_sorter::hardware::detail
```

## `include/calibration/ColorCalibration.hpp`

[Source aktif](../../code_hardware/include/calibration/ColorCalibration.hpp) · SHA-256 `bf28c5ee1cf80cb32759eeb66a6f3cc63c6c70d2517d94db639274a9ce048e6f`

```cpp
#pragma once

#include "hardware/ColorSensor.hpp"

namespace orange_sorter::calibration {

struct ColorReference {
    models::ColorReading reading{};
    uint8_t atime = 0;
    uint8_t gainX = 0;
};

struct CalibratedColor {
    float red = 0.0f;
    float green = 0.0f;
    float blue = 0.0f;
    float clear = 0.0f;
    bool valid = false;
    uint32_t capturedAtMs = 0;
};

// Apply exposure-matched optical references to raw or averaged count data.
// Outputs are unitless, independent of any classifier preprocessing.
hardware::ColorSensorError calibrateColor(const models::ColorReading& input,
                                          const ColorReference& black,
                                          const ColorReference& white,
                                          CalibratedColor& out);

}  // namespace orange_sorter::calibration
```

## `src/calibration/ColorCalibration.cpp`

[Source aktif](../../code_hardware/src/calibration/ColorCalibration.cpp) · SHA-256 `1491a7975a7e3242533c283c2845f954d5fdbdcf55717f5a890c98b25d422a58`

```cpp
#include "calibration/ColorCalibration.hpp"

#include <array>

#include "config/HardwareConfig.hpp"

namespace orange_sorter::calibration {
namespace {

using config::HardwareConfig;
using hardware::ColorSensorError;
using models::ColorReading;

constexpr std::array<uint16_t ColorReading::*, 4> kCountFields{
    &ColorReading::red, &ColorReading::green, &ColorReading::blue, &ColorReading::clear,
};

constexpr std::array<float CalibratedColor::*, 4> kCalibratedFields{
    &CalibratedColor::red, &CalibratedColor::green, &CalibratedColor::blue, &CalibratedColor::clear,
};

bool matchesActiveExposure(const ColorReference& reference) {
    return reference.reading.valid && reference.atime == HardwareConfig::kTcs34725NominalAtime &&
           reference.gainX == HardwareConfig::kTcs34725NominalGainX;
}

}  // namespace

ColorSensorError calibrateColor(const ColorReading& input, const ColorReference& black,
                                const ColorReference& white, CalibratedColor& out) {
    out = {};
    if (!matchesActiveExposure(black) || !matchesActiveExposure(white)) {
        return ColorSensorError::InvalidCalibration;
    }

    constexpr auto limit = HardwareConfig::tcsDigitalClippingLimit(HardwareConfig::kTcs34725NominalAtime);
    for (const auto count : kCountFields) {
        if (white.reading.*count >= limit || white.reading.*count <= black.reading.*count) {
            return ColorSensorError::InvalidCalibration;
        }
    }
    if (!input.valid) {
        return ColorSensorError::ReadFailed;
    }
    for (const auto count : kCountFields) {
        if (input.*count >= limit) {
            return ColorSensorError::Saturated;
        }
    }

    CalibratedColor result{};
    for (std::size_t i = 0; i < kCountFields.size(); ++i) {
        const int32_t low = black.reading.*kCountFields[i];
        const int32_t high = white.reading.*kCountFields[i];
        const int32_t value = input.*kCountFields[i];
        if (value < low || value > high) {
            return ColorSensorError::ReadFailed;
        }
        result.*kCalibratedFields[i] = static_cast<float>(value - low) / static_cast<float>(high - low);
    }
    result.capturedAtMs = input.capturedAtMs;
    result.valid = true;
    out = result;
    return ColorSensorError::Ok;
}

}  // namespace orange_sorter::calibration
```

## `include/calibration/Ec01Diameter.hpp`

[Source aktif](../../code_hardware/include/calibration/Ec01Diameter.hpp) · SHA-256 `1788b301fe99840d4e2cdb62edabb771aed7ee0073d63286e018b9d51f5202b6`

```cpp
#pragma once

namespace orange_sorter::calibration {

struct SizeCalibration {
    float d0Mm = 0.0f;
    float alphaDeg = 0.0f;
    float dMinMm = 0.0f;
    float dMaxMm = 0.0f;
};

// Rated transducer range, independent of the calibrated chamber window.
bool isRatedDistanceMm(float distanceMm);
bool isValidSizeCalibration(const SizeCalibration& profile);
bool estimateEc01DiameterMm(float distanceMm, const SizeCalibration& profile, float& outDiameterMm);

}  // namespace orange_sorter::calibration
```

## `src/calibration/Ec01Diameter.cpp`

[Source aktif](../../code_hardware/src/calibration/Ec01Diameter.cpp) · SHA-256 `6aa6a49836add1a2ff6f16f439b37402a7693dbd3c2e8112329ef24595ababb8`

```cpp
#include "calibration/Ec01Diameter.hpp"

#include <cmath>
#include <limits>

#include "config/HardwareConfig.hpp"

namespace orange_sorter::calibration {

bool isRatedDistanceMm(float distanceMm) {
    return distanceMm >= config::HardwareConfig::kHcSr04DeadZoneMm &&
           distanceMm <= config::HardwareConfig::kHcSr04RatedMaxDistanceMm;
}

bool isValidSizeCalibration(const SizeCalibration& profile) {
    return std::isfinite(profile.d0Mm) &&
           profile.alphaDeg >= 0.0f && profile.alphaDeg < 90.0f &&
           isRatedDistanceMm(profile.dMinMm) && isRatedDistanceMm(profile.dMaxMm) &&
           profile.dMinMm < profile.dMaxMm && profile.dMaxMm < profile.d0Mm;
}

bool estimateEc01DiameterMm(float distanceMm, const SizeCalibration& profile, float& outDiameterMm) {
    outDiameterMm = 0.0f;
    if (!isValidSizeCalibration(profile) ||
        !(distanceMm >= profile.dMinMm && distanceMm <= profile.dMaxMm)) {
        return false;
    }

    constexpr double kDegreesToRadians = 0.017453292519943295;
    const double d0 = profile.d0Mm;
    const double d = distanceMm;
    const double cosine = std::cos(profile.alphaDeg * kDegreesToRadians);
    const double denominator = d + d0 * cosine;
    if (!std::isfinite(denominator) || denominator <= 0.0) {
        return false;
    }

    // Factoring the difference of squares avoids cancellation near d0.
    const double diameter = (d0 - d) * (d0 + d) / denominator;
    if (!std::isfinite(diameter) || diameter <= 0.0 || diameter > std::numeric_limits<float>::max()) {
        return false;
    }
    const float narrowedMm = static_cast<float>(diameter);
    if (narrowedMm <= 0.0f) {
        return false;
    }
    outDiameterMm = narrowedMm;
    return true;
}

}  // namespace orange_sorter::calibration
```

## `test/hardware/smoke_03_tcs34725.cpp`

[Source aktif](../../code_hardware/test/hardware/smoke_03_tcs34725.cpp) · SHA-256 `a0754dfd7f86eb7432da13c3ef5894abdfec85b13ae5977114983a0e1b342ca7`

```cpp
#include <Arduino.h>

#include "config/SystemConfig.hpp"
#include "hardware/ColorSensor.hpp"
#include "utils/Logger.hpp"

using orange_sorter::config::SystemConfig;
using orange_sorter::hardware::ColorSensor;
using orange_sorter::hardware::ColorSensorError;
using orange_sorter::models::ColorReading;

namespace {
constexpr const char* kTag = "SMOKE3";
constexpr uint32_t kReadIntervalMs = 1000u;

ColorSensor gColorSensor;
bool gSensorReady = false;
uint32_t gLastReadMs = 0u;
void printReading(const char* kind, ColorSensorError error, const ColorReading& reading) {
    if (error != ColorSensorError::Ok || !reading.valid) {
        OS_LOG_WARN(kTag, "%s RGBC invalid, error=%u", kind, static_cast<unsigned>(error));
        return;
    }
    OS_LOG_INFO(kTag, "%s RGBC valid | R=%u | G=%u | B=%u | C=%u | uptime=%lu ms", kind,
                static_cast<unsigned>(reading.red), static_cast<unsigned>(reading.green),
                static_cast<unsigned>(reading.blue), static_cast<unsigned>(reading.clear),
                static_cast<unsigned long>(reading.capturedAtMs));
}
}  // namespace

void setup() {
    Serial.begin(SystemConfig::kSerialBaudRate);
    delay(200);

    OS_LOG_INFO(kTag, "=== Smoke Test 3: TCS34725 Raw Driver | A: average batch, R: re-init ===");
    const auto result = gColorSensor.begin();
    if (result != ColorSensorError::Ok) {
        OS_LOG_ERROR(kTag, "TCS34725 begin error=%u", static_cast<unsigned>(result));
        return;
    }
    gSensorReady = gColorSensor.isReady();
    if (gSensorReady) {
        OS_LOG_INFO(kTag, "TCS34725 initialized and responding.");
    } else {
        OS_LOG_ERROR(kTag, "TCS34725 did not ACK after initialization.");
    }
}

void loop() {
    if (Serial.available() > 0) {
        const int command = Serial.read();
        if (command == 'R' || command == 'r') {
            const auto result = gColorSensor.begin();
            gSensorReady = result == ColorSensorError::Ok;
            OS_LOG_INFO(kTag, "Re-init status=%u", static_cast<unsigned>(result));
            gLastReadMs = millis();
            return;
        }
        if (command == 'A' || command == 'a') {
            ColorReading average{};
            const uint32_t startedAtMs = millis();
            const auto result = gColorSensor.readAveraged(SystemConfig::kColorSampleCount, average);
            gLastReadMs = millis();
            printReading("AVERAGED", result, average);
            OS_LOG_INFO(kTag, "Batch elapsed=%lu ms", static_cast<unsigned long>(gLastReadMs - startedAtMs));
            return;
        }
    }

    if (!gSensorReady) {
        return;
    }

    const uint32_t nowMs = millis();
    if (nowMs - gLastReadMs >= kReadIntervalMs) {
        gLastReadMs = nowMs;
        ColorReading reading{};
        const auto result = gColorSensor.readRaw(reading);
        printReading("RAW", result, reading);
    }
}
```

## `test/hardware/smoke_04_hcsr04.cpp`

[Source aktif](../../code_hardware/test/hardware/smoke_04_hcsr04.cpp) · SHA-256 `b930aed30fa537b473fba777b2668c5f75961bbbf5044cc7aa28ed158558e42d`

```cpp
#include <Arduino.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>

#include "config/Pins.hpp"
#include "config/SystemConfig.hpp"
#include "hardware/SizeSensor.hpp"
#include "utils/Logger.hpp"

using orange_sorter::config::Pins;
using orange_sorter::config::SystemConfig;
using orange_sorter::hardware::SizeSensor;
using orange_sorter::hardware::SizeSensorError;

namespace {
constexpr const char* kTag = "SMOKE4";
constexpr uint32_t kMeasureIntervalMs = 500u;
SizeSensor gSizeSensor;
bool gInitialized = false;
uint32_t gLastMeasureMs = 0u;
// Candidate values are supplied explicitly for a single bench comparison.
char gCommand[80]{};
std::size_t gLength = 0;
bool gLineTooLong = false;

bool readProfile(const char* command, orange_sorter::calibration::SizeCalibration& profile) {
    constexpr char kPrefix[] = "SIZE ";
    if (std::strncmp(command, kPrefix, sizeof(kPrefix) - 1) != 0) {
        return false;
    }
    const char* cursor = command + sizeof(kPrefix) - 1;
    for (float* dest : {&profile.d0Mm, &profile.alphaDeg, &profile.dMinMm, &profile.dMaxMm}) {
        while (*cursor == ' ') {
            ++cursor;
        }
        char* end = nullptr;
        errno = 0;
        const float value = std::strtof(cursor, &end);
        if (end == cursor || errno == ERANGE || (*end != ' ' && *end != '\0')) {
            return false;
        }
        *dest = value;
        cursor = end;
    }
    while (*cursor == ' ') {
        ++cursor;
    }
    return *cursor == '\0' && orange_sorter::calibration::isValidSizeCalibration(profile);
}

bool pollBatchCommand() {
    if (Serial.available() <= 0) {
        return false;
    }
    const int ch = Serial.read();
    if (ch != '\r' && ch != '\n') {
        if (gLength + 1 < sizeof(gCommand) && ch >= ' ' && ch <= '~') {
            gCommand[gLength++] = static_cast<char>(ch);
        } else {
            gLineTooLong = true;
        }
        return false;
    }
    if (gLength == 0 && !gLineTooLong) {
        return false;
    }

    gCommand[gLength] = '\0';
    orange_sorter::calibration::SizeCalibration profile{};
    const bool valid = !gLineTooLong && readProfile(gCommand, profile);
    gLength = 0;
    gLineTooLong = false;
    if (!valid) {
        OS_LOG_WARN(kTag, "Use SIZE <d0_mm> <alpha_deg> <dmin_mm> <dmax_mm>");
        return false;
    }

    orange_sorter::models::SizeReading reading{};
    const uint32_t startedAtMs = millis();
    const auto result = gSizeSensor.readSize(profile, reading);
    // Resume the raw schedule from the end of the batch, including errors.
    gLastMeasureMs = millis();
    const auto elapsedMs = static_cast<unsigned long>(gLastMeasureMs - startedAtMs);
    OS_LOG_INFO(kTag, "CANDIDATE d0=%.3f mm | alpha=%.3f deg | window=[%.3f,%.3f] mm",
                profile.d0Mm, profile.alphaDeg, profile.dMinMm, profile.dMaxMm);
    if (result != SizeSensorError::Ok || !reading.valid) {
        OS_LOG_WARN(kTag, "CANDIDATE SIZE invalid | error=%u | elapsed=%lu ms",
                    static_cast<unsigned>(result), elapsedMs);
    } else {
        OS_LOG_INFO(kTag, "CANDIDATE SIZE median=%.3f mm | diameter=%.3f mm | uptime=%lu ms | elapsed=%lu ms",
                    reading.rawDistanceMm, reading.estimatedDiameterMm,
                    static_cast<unsigned long>(reading.capturedAtMs), elapsedMs);
    }
    return true;
}
}  // namespace

void setup() {
    const auto result = gSizeSensor.begin();
    Serial.begin(SystemConfig::kSerialBaudRate);
    delay(200);

    OS_LOG_INFO(kTag, "=== Smoke Test 4: HC-SR04 Raw Ultrasonic Distance ===");
    if (result != SizeSensorError::Ok) {
        OS_LOG_ERROR(kTag, "HC-SR04 begin error=%u", static_cast<unsigned>(result));
        return;
    }
    gInitialized = true;
    OS_LOG_INFO(kTag, "Single test batch: SIZE <d0_mm> <alpha_deg> <dmin_mm> <dmax_mm>");
    OS_LOG_INFO(kTag, "TRIG=GPIO%u idle LOW after setup | ECHO=GPIO%u via PROJECT_BASELINE.md divider",
                static_cast<unsigned>(Pins::kUltrasonicTrig),
                static_cast<unsigned>(Pins::kUltrasonicEcho));
}

void loop() {
    if (!gInitialized) {
        return;
    }
    if (pollBatchCommand()) {
        return;
    }

    const uint32_t nowMs = millis();
    if (nowMs - gLastMeasureMs < kMeasureIntervalMs) {
        return;
    }
    gLastMeasureMs = nowMs;

    float distanceMm = 0.0f;
    const auto result = gSizeSensor.readDistanceMm(distanceMm);
    if (result != SizeSensorError::Ok) {
        OS_LOG_WARN(kTag, "HC-SR04 raw distance invalid | error=%u", static_cast<unsigned>(result));
        return;
    }
    OS_LOG_INFO(kTag, "HC-SR04 rawDist=%.1f mm", distanceMm);
}
```
