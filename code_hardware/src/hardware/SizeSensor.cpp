#include "hardware/SizeSensor.hpp"

#include <Arduino.h>

#include <algorithm>
#include <array>

#include "config/HardwareConfig.hpp"
#include "config/Pins.hpp"
#include "config/SystemConfig.hpp"
#include "detail/SamplingTime.hpp"
#include "hardware/detail/UltrasonicReading.hpp"

namespace orange_sorter::hardware {
    namespace {
    using config::HardwareConfig;
    using config::Pins;
    using config::SystemConfig;
    using detail::kTriggerLowUs;

    constexpr uint32_t kRawBudgetUs = kTriggerLowUs + 
        HardwareConfig::kHcSr04TriggerPulseUs +
        HardwareConfig::kHcSr04EchoTimeoutUs
    ;

    static_assert(SystemConfig::kSizeSampleCount % 2 == 1, "Median requires an odd sample count");
    static_assert(SystemConfig::kSizeBatchBudgetUs >
        SystemConfig::kSizeSampleCount * (SystemConfig::kSizePingIdleUs + kRawBudgetUs)
    );

    }  // namespace

    SizeSensorError SizeSensor::begin() {
        pinMode(Pins::kUltrasonicTrig, OUTPUT);
        digitalWrite(Pins::kUltrasonicTrig, LOW);
        pinMode(Pins::kUltrasonicEcho, INPUT);
        initialized_ = true;
        hasLastPing_ = false;
        lastPingEndUs_ = 0u;

        return SizeSensorError::Ok;
    }

    SizeSensorError SizeSensor::readDistanceMm(float& outDistanceMm) {
        outDistanceMm = 0.0f;
        if (!initialized_) {
            return SizeSensorError::NotInitialized;
        }

        detail::triggerPing();
        const auto status = detail::distanceFromEcho(
            pulseIn(Pins::kUltrasonicEcho, HIGH, HardwareConfig::kHcSr04EchoTimeoutUs), 
            outDistanceMm
        );
        lastPingEndUs_ = micros();
        hasLastPing_ = true;
        return status;
    }

    SizeSensorError SizeSensor::readDistanceMmGuarded(float& outDistanceMm) {
        outDistanceMm = 0.0f;
        if (!initialized_) {
            return SizeSensorError::NotInitialized;
        }
        if (hasLastPing_) {
            const uint32_t elapsed = detail::elapsedUs(lastPingEndUs_);
            if (elapsed < SystemConfig::kSizePingIdleUs) {
                if (!detail::waitAtLeastUs(SystemConfig::kSizePingIdleUs - elapsed)) {
                    return SizeSensorError::OutOfRange;
                }
            }
        }
        return readDistanceMm(outDistanceMm);
    }

    void SizeSensor::noteExternalPingCompleted() {
        lastPingEndUs_ = micros();
        hasLastPing_ = true;
    }

    void detail::triggerPing() {
        digitalWrite(Pins::kUltrasonicTrig, LOW);
        delayMicroseconds(kTriggerLowUs);
        digitalWrite(Pins::kUltrasonicTrig, HIGH);
        delayMicroseconds(HardwareConfig::kHcSr04TriggerPulseUs);
        digitalWrite(Pins::kUltrasonicTrig, LOW);
    }

    SizeSensorError detail::distanceFromEcho(unsigned long echoUs, float& outDistanceMm) {
        outDistanceMm = 0.0f;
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

        constexpr uint32_t kLatestWaitStartUs = SystemConfig::kSizeBatchBudgetUs - 
            (SystemConfig::kSizePingIdleUs + kRawBudgetUs)
        ;

        constexpr uint32_t kLatestPingStartUs = SystemConfig::kSizeBatchBudgetUs - kRawBudgetUs;
        detail::DistancesMm distancesMm{};

        for (float& distanceMm : distancesMm) {
            // Always wait after entering the batch and after each completed ping.
            // This also protects a new batch immediately following a failed ping.
            if (detail::elapsedUs(batchStartedUs) >= kLatestWaitStartUs 
                || !detail::waitAtLeastUs(SystemConfig::kSizePingIdleUs) 
                || detail::elapsedUs(batchStartedUs) >= kLatestPingStartUs
            ){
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

        models::SizeReading candidate{};
        const auto result = detail::estimateSize(distancesMm, profile, millis(), candidate);
        if (result != SizeSensorError::Ok 
            || detail::elapsedUs(batchStartedUs) >= SystemConfig::kSizeBatchBudgetUs
        ){
            return SizeSensorError::OutOfRange;
        }

        outReading = candidate;
        return SizeSensorError::Ok;
    }

    SizeSensorError detail::estimateSize(
        DistancesMm& distancesMm, 
        const calibration::SizeCalibration& profile,
        uint32_t capturedAtMs, models::SizeReading& outReading
    ){
        outReading = {};
        const auto inWindow = std::count_if(distancesMm.begin(), distancesMm.end(), [&](float distanceMm) {
            return distanceMm >= profile.dMinMm && distanceMm <= profile.dMaxMm;
        });

        if (inWindow <= SystemConfig::kSizeSampleCount / 2) {
            return SizeSensorError::OutOfRange;
        }

        std::sort(distancesMm.begin(), distancesMm.end());
        const float medianMm = distancesMm[distancesMm.size() / 2];
        float diameterMm = 0.0f;

        if (!calibration::estimateEc01DiameterMm(medianMm, profile, diameterMm)) {
            return SizeSensorError::OutOfRange;
        }

        outReading = {medianMm, diameterMm, true, capturedAtMs};
        return SizeSensorError::Ok;
    }
}  // namespace orange_sorter::hardware
