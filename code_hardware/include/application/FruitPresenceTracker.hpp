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
        FruitPresenceTracker(PresenceProfile profile, PresencePolicy policy, uint32_t firstCycleId = 1,
                             models::CalibrationOrigin allowedOrigin = models::CalibrationOrigin::Synthetic);
        FruitPresenceTracker(const FruitPresenceTracker&) = delete;
        FruitPresenceTracker& operator=(const FruitPresenceTracker&) = delete;

        bool profileValid() const;
        
        bool matchesProfile(
            models::MeasurementProvenance provenance,
            const calibration::SizeCalibration& chamber
        ) const;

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
