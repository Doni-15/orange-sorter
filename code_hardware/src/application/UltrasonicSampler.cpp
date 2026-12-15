#include "application/UltrasonicSampler.hpp"

#include <Arduino.h>

#include "config/HardwareConfig.hpp"
#include "config/SystemConfig.hpp"

namespace orange_sorter::application {
    using config::HardwareConfig;
    using config::SystemConfig;
    using hardware::SizeSensorError;

    UltrasonicSampler::UltrasonicSampler() : UltrasonicSampler(EchoPort{}) {}
    UltrasonicSampler::UltrasonicSampler(EchoPort port) : port_(port), lastReturnUs_(micros()) {}

    hardware::SizeSensorError UltrasonicSampler::begin() {
        if (!idle() || measurementReserved_) {
            return SizeSensorError::OutOfRange;
        }

        const auto status = sensor_.begin();
        captureReady_ = status == SizeSensorError::Ok && port_.bound() && port_.stop(port_.context);
        captureCleanupFailed_ = status == SizeSensorError::Ok && port_.bound() && !captureReady_;
        lastCapturedPresence_.reset();

        lastReturnUs_ = micros();
        return port_.bound() && !captureReady_ ? SizeSensorError::NotInitialized : status;
    }

    uint32_t UltrasonicSampler::nextPingId() {
        const uint32_t id = nextPingId_++;
        if (nextPingId_ == 0) {
            nextPingId_ = 1;
        }
        return id;
    }

    std::optional<PresenceSample> UltrasonicSampler::tryReadPresence() {
        const uint32_t elapsedUs = static_cast<uint32_t>(micros()) - lastReturnUs_;
        if (!idle() || port_.bound() || elapsedUs < SystemConfig::kSizePingIdleUs) {
            return std::nullopt;
        }

        PresenceSample sample{};
        sample.pingId = nextPingId();
        sample.status = sensor_.readDistanceMm(sample.distanceMm);
        lastReturnUs_ = micros();
        sample.capturedAtMs = millis();
        return sample;
    }

    hardware::SizeSensorError UltrasonicSampler::readSize(
        const calibration::SizeCalibration& profile,
        models::SizeReading& outReading
    ) {
        if (!idle() || port_.bound()) {
            outReading = {};
            return SizeSensorError::OutOfRange;
        }

        const auto status = sensor_.readSize(profile, outReading);
        lastReturnUs_ = micros();
        return status;
    }

    bool UltrasonicSampler::stopPing() {
        pingActive_ = false;
        const bool drained = port_.stop(port_.context);
        captureCleanupFailed_ = captureCleanupFailed_ || !drained;
        captureReady_ = captureReady_ && drained;
        lastReturnUs_ = micros();
        return drained;
    }

    std::optional<PresenceSample> UltrasonicSampler::pollPing() {
        if (!pingActive_) {
            if (static_cast<uint32_t>(micros()) - lastReturnUs_ < SystemConfig::kSizePingIdleUs) {
                return std::nullopt;
            }

            pingId_ = nextPingId();
            if (!captureReady_) {
                lastReturnUs_ = micros();
                return PresenceSample{pingId_, millis(), SizeSensorError::NotInitialized, 0.0f};
            }

            if (!port_.start(port_.context, pingId_, triggerEndUs_)) {
                const bool drained = stopPing();
                return PresenceSample{
                    pingId_, millis(),
                    drained 
                        ? SizeSensorError::EchoTimeout 
                        : SizeSensorError::NotInitialized, 0.0f
                };
            }

            pingActive_ = true;
            return std::nullopt;
        }

        const auto pulse = port_.snapshot(port_.context);
        const uint32_t offsetUs = pulse ? pulse->capturedAtUs - triggerEndUs_ : 0;
        const uint32_t elapsedUs = static_cast<uint32_t>(micros()) - triggerEndUs_;

        const bool validPulse = pulse && pulse->generation == pingId_ 
            && offsetUs <= elapsedUs 
            && offsetUs < HardwareConfig::kHcSr04EchoTimeoutUs && pulse->widthUs != 0 
            && pulse->widthUs <= offsetUs
        ;

        if (!validPulse && elapsedUs < HardwareConfig::kHcSr04EchoTimeoutUs) {
            return std::nullopt;
        }

        PresenceSample sample{pingId_, millis(), SizeSensorError::EchoTimeout, 0.0f};
        if (validPulse) {
            sample.capturedAtMs = pulse->capturedAtMs;
            sample.status = hardware::detail::distanceFromEcho(pulse->widthUs, sample.distanceMm);
        }

        if (!stopPing()) {
            sample.status = SizeSensorError::NotInitialized;
            sample.distanceMm = 0.0f;
        }

        return sample;
    }

    std::optional<PresenceSample> UltrasonicSampler::pollCapturedPresence() {
        if (measurementReserved_ || owner_ == Owner::Batch) {
            return std::nullopt;
        }

        const auto sample = pollPing();
        owner_ = pingActive_ ? Owner::Presence : Owner::Idle;
        if (sample) {
            lastCapturedPresence_ = sample;
        }
        return sample;
    }

    SizeSensorError UltrasonicSampler::startCapturedSize(const calibration::SizeCalibration& profile) {
        if (!captureReady_) {
            return SizeSensorError::NotInitialized;
        }

        if (!idle() || !calibration::isValidSizeCalibration(profile)) {
            return SizeSensorError::OutOfRange;
        }

        owner_ = Owner::Batch;
        profile_ = profile;
        captured_ = 0;
        batchStartedUs_ = micros();
        return SizeSensorError::Ok;
    }

    SizeSensorError UltrasonicSampler::finishSize(SizeSensorError status) {
        const bool drained = !pingActive_ || stopPing();
        lastReturnUs_ = micros();
        owner_ = Owner::Idle;
        return drained ? status : SizeSensorError::NotInitialized;
    }

    std::optional<SizeSensorError> UltrasonicSampler::pollCapturedSize(models::SizeReading& out) {
        out = {};
        if (owner_ != Owner::Batch) {
            return SizeSensorError::OutOfRange;
        }

        const uint32_t elapsedUs = static_cast<uint32_t>(micros()) - batchStartedUs_;
        constexpr uint32_t maxPingUs = 
            HardwareConfig::kHcSr04EchoTimeoutUs +
            HardwareConfig::kHcSr04TriggerPulseUs + 
            hardware::detail::kTriggerLowUs
        ;

        if (elapsedUs >= SystemConfig::kSizeBatchBudgetUs ||
            (!pingActive_ && elapsedUs >= SystemConfig::kSizeBatchBudgetUs - maxPingUs)) {
            return finishSize(SizeSensorError::OutOfRange);
        }

        if (elapsedUs < SystemConfig::kSizePingIdleUs) {
            return std::nullopt;
        }

        const auto sample = pollPing();
        if (!sample) {
            return std::nullopt;
        }

        if (sample->status != SizeSensorError::Ok) {
            return finishSize(sample->status);
        }

        if (!calibration::isRatedDistanceMm(sample->distanceMm) ||
            static_cast<uint32_t>(micros()) - batchStartedUs_ >= SystemConfig::kSizeBatchBudgetUs) {
            return finishSize(SizeSensorError::OutOfRange);
        }

        distancesMm_[captured_++] = sample->distanceMm;
        if (captured_ < distancesMm_.size()) {
            return std::nullopt;
        }

        models::SizeReading candidate{};
        const auto status = hardware::detail::estimateSize(
            distancesMm_, profile_, sample->capturedAtMs, candidate
        );
        
        if (static_cast<uint32_t>(micros()) - batchStartedUs_ >= SystemConfig::kSizeBatchBudgetUs) {
            return finishSize(SizeSensorError::OutOfRange);
        }

        if (status == SizeSensorError::Ok) {
            out = candidate;
        }

        return finishSize(status);
    }

    bool UltrasonicSampler::cancelCapture() {
        return idle() || finishSize(SizeSensorError::Ok) == SizeSensorError::Ok;
    }

    bool UltrasonicSampler::reserveForMeasurement() {
        if (!captureReady_ || !idle() || measurementReserved_) {
            return false;
        }
        
        measurementReserved_ = true;
        return true;
    }

    void UltrasonicSampler::releaseMeasurement() {
        if (idle()) {
            measurementReserved_ = false;
        }
    }

}  // namespace orange_sorter::application
