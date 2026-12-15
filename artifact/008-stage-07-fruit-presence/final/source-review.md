# Stage 7 — Source lengkap untuk review

> Snapshot historis. Status penerimaan dan replay tambahan dicatat pada [gate final](README.md).

Snapshot tinjauan dari working tree pada verifikasi Stage 7, 13 Desember 2026 WIB. Sumber aktif berada di path yang ditautkan. [Manifest SHA-256](source.sha256)

## FruitPresenceTracker.hpp

[Source aktif](../../../code_hardware/include/application/FruitPresenceTracker.hpp)

```cpp
#pragma once

#include <cstdint>
#include <optional>

#include "hardware/SizeSensor.hpp"
#include "models/FruitMeasurement.hpp"

namespace orange_sorter::application {

struct PresenceSample {
    uint32_t pingId = 0;
    uint32_t capturedAtMs = 0;
    hardware::SizeSensorError status = hardware::SizeSensorError::NotInitialized;
    float distanceMm = 0.0f;
};

struct PresenceProfile {
    models::MeasurementProvenance provenance{};
    calibration::SizeCalibration chamber{};
    float emptyMinMm = 0.0f;
    float emptyMaxMm = 0.0f;
};

struct PresencePolicy {
    uint8_t arrivalCount = 0;
    uint8_t exitCount = 0;
    uint32_t maxSampleAgeMs = 0;
    uint32_t maxGapMs = 0;
};

enum class PresenceState : uint8_t { Unknown, Empty, Occupied, AwaitingExit };
enum class PresenceEcho : uint8_t { FruitRange, EmptyRange, Ambiguous, Invalid, Timeout, Stale };
enum class PresenceEventKind : uint8_t { Arrival, Exit };

struct PresenceEvent {
    PresenceEventKind kind;
    uint32_t cycleId;
    uint32_t pingId;
    uint32_t capturedAtMs;
    models::MeasurementProvenance provenance;
};

struct PresenceView {
    PresenceState state = PresenceState::Unknown;
    uint32_t cycleId = 0;
    std::optional<PresenceEcho> lastEcho{};
    bool liveEvidence = false;
    bool unexpectedEmpty = false;
};

struct PresenceUpdate {
    PresenceView view{};
    std::optional<PresenceEvent> event{};
};

// One synchronous observation session. Caller timestamps must use the sensor
// clock epoch and stay within half-range of the tracked time/serial watermarks.
class FruitPresenceTracker {
public:
    FruitPresenceTracker(PresenceProfile profile, PresencePolicy policy, uint32_t firstCycleId = 1);
    FruitPresenceTracker(const FruitPresenceTracker&) = delete;
    FruitPresenceTracker& operator=(const FruitPresenceTracker&) = delete;

    bool profileValid() const;
    bool matchesProfile(models::MeasurementProvenance provenance,
                        const calibration::SizeCalibration& chamber) const;

    PresenceUpdate observe(const PresenceSample& sample, uint32_t nowMs);
    // lastEcho is diagnostic history. liveEvidence ages independently of the latch.
    PresenceView view(uint32_t nowMs) const;
    // Authorizes observation of exit for this cycle. This method has no actuator effect.
    bool authorizeExit(uint32_t cycleId, uint32_t nowMs);
    // Caller invalidates before giving up presence polling for a batch attempt.
    void invalidateEvidence(uint32_t nowMs);
    // Drops cycle/arm while preserving sequence watermarks within this session.
    void reset(uint32_t nowMs);

private:
    PresenceEcho classify(const PresenceSample& sample, uint32_t nowMs);
    void clearEvidence();

    const PresenceProfile profile_;
    const PresencePolicy policy_;
    const bool profileValid_;
    uint32_t nextCycleId_;
    PresenceView view_{};
    uint32_t lastPingId_ = 0;
    std::optional<uint32_t> lastCaptureMs_{};
    std::optional<uint32_t> evidenceCutoffMs_{};
    uint8_t streak_ = 0;
};

}  // namespace orange_sorter::application
```

## FruitPresenceTracker.cpp

[Source aktif](../../../code_hardware/src/application/FruitPresenceTracker.cpp)

```cpp
#include "application/FruitPresenceTracker.hpp"

#include "config/SystemConfig.hpp"

namespace orange_sorter::application {
namespace {

constexpr uint32_t kHalfRange = uint32_t{1} << 31;
constexpr uint32_t kUsPerMs = 1000;
constexpr uint32_t kMinCaptureGapMs = config::SystemConfig::kSizePingIdleUs / kUsPerMs;

bool strictlyAfter(uint32_t candidate, uint32_t reference) {
    const uint32_t elapsed = candidate - reference;
    return elapsed != 0 && elapsed < kHalfRange;
}

bool validConfiguration(const PresenceProfile& profile, const PresencePolicy& policy) {
    return profile.provenance.profileId != 0 &&
           profile.provenance.origin == models::CalibrationOrigin::Synthetic &&
           calibration::isValidSizeCalibration(profile.chamber) &&
           calibration::isRatedDistanceMm(profile.emptyMinMm) &&
           calibration::isRatedDistanceMm(profile.emptyMaxMm) &&
           profile.chamber.dMaxMm < profile.emptyMinMm &&
           profile.emptyMinMm < profile.emptyMaxMm &&
           policy.arrivalCount != 0 && policy.exitCount != 0 &&
           policy.maxSampleAgeMs != 0 && policy.maxSampleAgeMs < kHalfRange &&
           policy.maxGapMs != 0 && policy.maxGapMs >= kMinCaptureGapMs &&
           policy.maxGapMs < kHalfRange;
}

uint32_t nextId(uint32_t id) {
    return ++id == 0 ? 1 : id;
}

}  // namespace

FruitPresenceTracker::FruitPresenceTracker(PresenceProfile profile, PresencePolicy policy,
                                           uint32_t firstCycleId)
    : profile_(profile), policy_(policy), profileValid_(validConfiguration(profile, policy)),
      nextCycleId_(firstCycleId == 0 ? 1 : firstCycleId) {}

bool FruitPresenceTracker::profileValid() const {
    return profileValid_;
}

bool FruitPresenceTracker::matchesProfile(models::MeasurementProvenance provenance,
                                         const calibration::SizeCalibration& chamber) const {
    return profileValid_ && provenance.profileId == profile_.provenance.profileId &&
           provenance.origin == profile_.provenance.origin &&
           chamber.d0Mm == profile_.chamber.d0Mm && chamber.alphaDeg == profile_.chamber.alphaDeg &&
           chamber.dMinMm == profile_.chamber.dMinMm && chamber.dMaxMm == profile_.chamber.dMaxMm;
}

PresenceEcho FruitPresenceTracker::classify(const PresenceSample& sample, uint32_t nowMs) {
    if (!profileValid_) {
        return PresenceEcho::Invalid;
    }
    if (sample.pingId == 0 || (lastPingId_ != 0 && !strictlyAfter(sample.pingId, lastPingId_))) {
        return PresenceEcho::Stale;
    }
    if (lastPingId_ != 0 && sample.pingId != nextId(lastPingId_)) {
        clearEvidence();
    }
    // Consume a new ping ID even if its capture or payload fails validation.
    lastPingId_ = sample.pingId;

    if (nowMs - sample.capturedAtMs > policy_.maxSampleAgeMs ||
        (evidenceCutoffMs_ && !strictlyAfter(sample.capturedAtMs, *evidenceCutoffMs_))) {
        return PresenceEcho::Stale;
    }
    if (lastCaptureMs_) {
        const uint32_t gap = sample.capturedAtMs - *lastCaptureMs_;
        if (!strictlyAfter(sample.capturedAtMs, *lastCaptureMs_) || gap < kMinCaptureGapMs) {
            return PresenceEcho::Stale;
        }
        if (gap > policy_.maxGapMs) {
            clearEvidence();
        }
    }
    lastCaptureMs_ = sample.capturedAtMs;
    // The capture watermark now also excludes anything at/before this cutoff.
    evidenceCutoffMs_.reset();

    if (sample.status == hardware::SizeSensorError::EchoTimeout) {
        return PresenceEcho::Timeout;
    }
    if (sample.status != hardware::SizeSensorError::Ok ||
        !calibration::isRatedDistanceMm(sample.distanceMm)) {
        return PresenceEcho::Invalid;
    }
    if (sample.distanceMm >= profile_.chamber.dMinMm && sample.distanceMm <= profile_.chamber.dMaxMm) {
        return PresenceEcho::FruitRange;
    }
    if (sample.distanceMm >= profile_.emptyMinMm && sample.distanceMm <= profile_.emptyMaxMm) {
        return PresenceEcho::EmptyRange;
    }
    return PresenceEcho::Ambiguous;
}

PresenceUpdate FruitPresenceTracker::observe(const PresenceSample& sample, uint32_t nowMs) {
    const auto echo = classify(sample, nowMs);
    const bool fruit = echo == PresenceEcho::FruitRange;
    const bool empty = echo == PresenceEcho::EmptyRange;
    if (view_.lastEcho != echo || (!fruit && !empty)) {
        clearEvidence();
    }
    view_.lastEcho = echo;

    if (!fruit && !empty) {
        return {view(nowMs), std::nullopt};
    }
    const uint8_t required = fruit ? policy_.arrivalCount : policy_.exitCount;
    if (streak_ < required) {
        ++streak_;
    }
    if (streak_ < required) {
        return {view(nowMs), std::nullopt};
    }

    std::optional<PresenceEvent> event;
    if (fruit) {
        if (view_.state == PresenceState::Unknown || view_.state == PresenceState::Empty) {
            view_.state = PresenceState::Occupied;
            view_.cycleId = nextCycleId_;
            nextCycleId_ = nextId(nextCycleId_);
            event = {PresenceEventKind::Arrival, view_.cycleId, sample.pingId,
                     sample.capturedAtMs, profile_.provenance};
        }
        view_.unexpectedEmpty = false;
        view_.liveEvidence = true;
    } else if (view_.state == PresenceState::Occupied) {
        view_.unexpectedEmpty = true;
        view_.liveEvidence = false;
    } else {
        if (view_.state == PresenceState::AwaitingExit) {
            event = {PresenceEventKind::Exit, view_.cycleId, sample.pingId,
                     sample.capturedAtMs, profile_.provenance};
        }
        view_.state = PresenceState::Empty;
        view_.cycleId = 0;
        view_.liveEvidence = true;
    }
    return {view(nowMs), event};
}

PresenceView FruitPresenceTracker::view(uint32_t nowMs) const {
    auto current = view_;
    current.liveEvidence = current.liveEvidence && lastCaptureMs_ &&
                           nowMs - *lastCaptureMs_ <= policy_.maxSampleAgeMs;
    return current;
}

bool FruitPresenceTracker::authorizeExit(uint32_t cycleId, uint32_t nowMs) {
    if (view_.state != PresenceState::Occupied || view_.cycleId != cycleId ||
        !view(nowMs).liveEvidence) {
        return false;
    }
    view_.state = PresenceState::AwaitingExit;
    invalidateEvidence(nowMs);
    return true;
}

void FruitPresenceTracker::clearEvidence() {
    streak_ = 0;
    view_.liveEvidence = false;
}

void FruitPresenceTracker::invalidateEvidence(uint32_t nowMs) {
    clearEvidence();
    evidenceCutoffMs_ = nowMs;
}

void FruitPresenceTracker::reset(uint32_t nowMs) {
    view_ = {};
    invalidateEvidence(nowMs);
}

}  // namespace orange_sorter::application
```

## UltrasonicSampler.hpp

[Source aktif](../../../code_hardware/include/application/UltrasonicSampler.hpp)

```cpp
#pragma once

#include "application/FruitPresenceTracker.hpp"

namespace orange_sorter::application {

// Both acquisition paths for a chamber must use this instance sequentially.
// There is no concurrent access contract. The driver is owned privately so
// there is no raw driver entry point through this instance.
class UltrasonicSampler {
public:
    UltrasonicSampler();
    UltrasonicSampler(const UltrasonicSampler&) = delete;
    UltrasonicSampler& operator=(const UltrasonicSampler&) = delete;

    hardware::SizeSensorError begin();
    // No value when not due. When due this can block in pulseIn.
    std::optional<PresenceSample> tryReadPresence();
    // SizeSensor owns the initial and intra-batch waits. Always rebases the
    // guard for the next standalone ping, including failed batches.
    hardware::SizeSensorError readSize(const calibration::SizeCalibration& profile,
                                      models::SizeReading& outReading);

private:
    hardware::SizeSensor sensor_{};
    uint32_t lastReturnUs_;
    uint32_t nextPingId_ = 1;
};

}  // namespace orange_sorter::application
```

## UltrasonicSampler.cpp

[Source aktif](../../../code_hardware/src/application/UltrasonicSampler.cpp)

```cpp
#include "application/UltrasonicSampler.hpp"

#include <Arduino.h>

#include "config/SystemConfig.hpp"

namespace orange_sorter::application {

UltrasonicSampler::UltrasonicSampler() : lastReturnUs_(micros()) {}

hardware::SizeSensorError UltrasonicSampler::begin() {
    const auto status = sensor_.begin();
    lastReturnUs_ = micros();
    return status;
}

std::optional<PresenceSample> UltrasonicSampler::tryReadPresence() {
    const uint32_t elapsedUs = static_cast<uint32_t>(micros()) - lastReturnUs_;
    if (elapsedUs < config::SystemConfig::kSizePingIdleUs) {
        return std::nullopt;
    }
    PresenceSample sample{};
    sample.pingId = nextPingId_++;
    if (nextPingId_ == 0) {
        nextPingId_ = 1;
    }
    sample.status = sensor_.readDistanceMm(sample.distanceMm);
    lastReturnUs_ = micros();
    sample.capturedAtMs = millis();
    return sample;
}

hardware::SizeSensorError UltrasonicSampler::readSize(const calibration::SizeCalibration& profile,
                                                      models::SizeReading& outReading) {
    const auto status = sensor_.readSize(profile, outReading);
    lastReturnUs_ = micros();
    return status;
}

}  // namespace orange_sorter::application
```
