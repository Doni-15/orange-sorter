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

        bool validConfiguration(const PresenceProfile& profile, const PresencePolicy& policy,
                                models::CalibrationOrigin allowedOrigin) {
            using models::CalibrationOrigin;
            return profile.provenance.profileId != 0 
                && (allowedOrigin == CalibrationOrigin::Synthetic || allowedOrigin == CalibrationOrigin::Physical)
                && profile.provenance.origin == allowedOrigin
                && calibration::isValidSizeCalibration(profile.chamber) 
                && calibration::isRatedDistanceMm(profile.emptyMinMm) 
                && calibration::isRatedDistanceMm(profile.emptyMaxMm)
                && profile.chamber.dMaxMm < profile.emptyMinMm 
                && profile.emptyMinMm < profile.emptyMaxMm 
                && policy.arrivalCount != 0 && policy.exitCount != 0 
                && policy.maxSampleAgeMs != 0 && policy.maxSampleAgeMs < kHalfRange 
                && policy.maxGapMs != 0 && policy.maxGapMs >= kMinCaptureGapMs 
                && policy.maxGapMs < kHalfRange
            ;
        }

        uint32_t nextId(uint32_t id) {
            return ++id == 0 ? 1 : id;
        }

    }  // namespace

    FruitPresenceTracker::FruitPresenceTracker(
        PresenceProfile profile, 
        PresencePolicy policy,
        uint32_t firstCycleId,
        models::CalibrationOrigin allowedOrigin
    ) : 
        profile_(profile), 
        policy_(policy), 
        profileValid_(validConfiguration(profile, policy, allowedOrigin)),
        nextCycleId_(firstCycleId == 0 ? 1 : firstCycleId) 
    {}

    bool FruitPresenceTracker::profileValid() const {
        return profileValid_;
    }

    bool FruitPresenceTracker::matchesProfile(
        models::MeasurementProvenance provenance,
        const calibration::SizeCalibration& chamber) 
    const {
        return profileValid_ 
            && provenance.profileId == profile_.provenance.profileId 
            && provenance.origin == profile_.provenance.origin 
            && chamber.d0Mm == profile_.chamber.d0Mm 
            && chamber.alphaDeg == profile_.chamber.alphaDeg 
            && chamber.dMinMm == profile_.chamber.dMinMm 
            && chamber.dMaxMm == profile_.chamber.dMaxMm
        ;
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

        if (nowMs - sample.capturedAtMs > policy_.maxSampleAgeMs 
            || (evidenceCutoffMs_ && !strictlyAfter(sample.capturedAtMs, *evidenceCutoffMs_))
        ){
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

                event = {
                    PresenceEventKind::Arrival, 
                    view_.cycleId, sample.pingId,
                    sample.capturedAtMs, 
                    profile_.provenance
                };
            }
            view_.unexpectedEmpty = false;
            view_.liveEvidence = true;

        } 
        else if (view_.state == PresenceState::Occupied) {
            view_.unexpectedEmpty = true;
            view_.liveEvidence = false;
        } 
        else {
            if (view_.state == PresenceState::AwaitingExit) {
                event = {
                    PresenceEventKind::Exit, view_.cycleId, sample.pingId,
                    sample.capturedAtMs, profile_.provenance
                };
            }

            view_.state = PresenceState::Empty;
            view_.cycleId = 0;
            view_.liveEvidence = true;
        }
        return {view(nowMs), event};
    }

    PresenceView FruitPresenceTracker::view(uint32_t nowMs) const {
        auto current = view_;
        current.liveEvidence = current.liveEvidence 
            && lastCaptureMs_ 
            && nowMs - *lastCaptureMs_ <= policy_.maxSampleAgeMs
        ;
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
