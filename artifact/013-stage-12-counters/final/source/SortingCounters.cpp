#include "application/SortingCounters.hpp"

#include <cmath>
#include <limits>

#include "hardware/SortingActuator.hpp"

namespace orange_sorter::application {
namespace {

using models::MaturityCategory;
using models::TargetBin;

constexpr uint32_t kHalfU32 = static_cast<uint32_t>(std::numeric_limits<int32_t>::max());
constexpr uint32_t kMaxU32 = std::numeric_limits<uint32_t>::max();
constexpr float kGuideAngleMatchTolDeg = 0.05f;

CounterBucket classifyBucket(const SortingEventRecord& event) {
    if ((event.disposition == CycleDisposition::Success || event.disposition == CycleDisposition::Fault) &&
        event.openAccepted && event.chamberExit &&
        event.hasMeasurement && event.hasClassification &&
        event.hasRoute && event.hasGuideCommandDeg) {
        const auto bin = event.record.classification.targetBin;
        const auto mat = event.record.classification.maturity;
        const auto expectedDeg = hardware::SortingActuator::angleForBin(bin);
        if (expectedDeg && std::fabs(event.record.servoS2AngleDeg - *expectedDeg) <= kGuideAngleMatchTolDeg) {
            if (bin == TargetBin::W1_Mentah && mat == MaturityCategory::Mentah) {
                return CounterBucket::Mentah;
            }
            if (bin == TargetBin::W2_SetengahMatang && mat == MaturityCategory::SetengahMatang) {
                return CounterBucket::SetengahMatang;
            }
            if (bin == TargetBin::W3_Matang && mat == MaturityCategory::Matang) {
                return CounterBucket::Matang;
            }
        }
    }
    return CounterBucket::Invalid;
}

uint32_t* bucketSlot(hardware::SortingCountersSnapshot& snap, CounterBucket bucket) {
    switch (bucket) {
        case CounterBucket::Mentah: return &snap.mentahCount;
        case CounterBucket::SetengahMatang: return &snap.setengahMatangCount;
        case CounterBucket::Matang: return &snap.matangCount;
        case CounterBucket::Invalid: return &snap.invalidCount;
        default: return nullptr;
    }
}

uint32_t bucketValue(const hardware::SortingCountersSnapshot& snap, CounterBucket bucket) {
    switch (bucket) {
        case CounterBucket::Mentah: return snap.mentahCount;
        case CounterBucket::SetengahMatang: return snap.setengahMatangCount;
        case CounterBucket::Matang: return snap.matangCount;
        case CounterBucket::Invalid: return snap.invalidCount;
        default: return kMaxU32;
    }
}

}  // namespace

SortingCounters::SortingCounters(hardware::SortingCountersSnapshot initial) : snapshot_(initial) {}

CounterError SortingCounters::validateCandidate(const SortingEventRecord& event, CounterBucket& outBucket) const {
    outBucket = CounterBucket::None;
    if (validateEventRecord(event) != EventLogError::Ok) {
        return CounterError::InvalidEvent;
    }
    // Fail-closed: a Rejected cycle holds S1 closed and must never carry gate-release or exit flags.
    if (event.disposition == CycleDisposition::Rejected &&
        (event.openAccepted || event.commandedOpen || event.chamberExit)) {
        return CounterError::InvalidEvent;
    }

    if (hasSeenCycle_) {
        const uint32_t delta = event.record.sequenceId - lastSeenCycleId_;
        if (delta == 0u) {
            return CounterError::DuplicateCycle;
        }
        if (delta > kHalfU32) {
            return CounterError::StaleOrOutOfOrderCycle;
        }
    }

    const CounterBucket bucket = classifyBucket(event);
    outBucket = bucket;
    if (bucketValue(snapshot_, bucket) == kMaxU32) {
        return CounterError::CounterOverflow;
    }
    return CounterError::Ok;
}

CounterError SortingCounters::apply(const SortingEventRecord& event, CounterUpdate& outUpdate) {
    outUpdate = {};
    CounterBucket bucket = CounterBucket::None;
    const CounterError check = validateCandidate(event, bucket);
    if (check != CounterError::Ok) {
        if (check == CounterError::CounterOverflow) {
            diagnostics_.overflowDetected = true;
            const bool confirmedExit = event.openAccepted && event.chamberExit;
            outUpdate.bucket = bucket;
            outUpdate.cycleId = event.record.sequenceId;
            outUpdate.counted = false;
            outUpdate.confirmedExit = confirmedExit;
            outUpdate.completedCycle = (event.disposition == CycleDisposition::Success);
            outUpdate.faultAfterExit = (event.disposition == CycleDisposition::Fault && confirmedExit);
            outUpdate.physicalArrivalConfirmed = false;
        }
        return check;
    }

    uint32_t* slot = bucketSlot(snapshot_, bucket);
    if (!slot) {
        return CounterError::InvalidEvent;
    }

    ++(*slot);
    ++diagnostics_.totalAccountedCycles;

    const bool confirmedExit = event.openAccepted && event.chamberExit;
    const bool completedCycle = (event.disposition == CycleDisposition::Success);
    const bool faultAfterExit = (event.disposition == CycleDisposition::Fault && confirmedExit);

    if (confirmedExit) {
        ++diagnostics_.confirmedExitCycles;
        if (completedCycle) {
            ++diagnostics_.completedSuccessCycles;
        } else if (faultAfterExit) {
            ++diagnostics_.faultAfterExitCycles;
        }
    } else {
        ++diagnostics_.rejectedOrFaultBeforeExitCycles;
    }

    hasSeenCycle_ = true;
    lastSeenCycleId_ = event.record.sequenceId;

    outUpdate.bucket = bucket;
    outUpdate.cycleId = event.record.sequenceId;
    outUpdate.counted = true;
    outUpdate.confirmedExit = confirmedExit;
    outUpdate.completedCycle = completedCycle;
    outUpdate.faultAfterExit = faultAfterExit;
    outUpdate.physicalArrivalConfirmed = false;
    return CounterError::Ok;
}

void SortingCounters::reset() {
    snapshot_ = {};
    diagnostics_ = {};
    hasSeenCycle_ = false;
    lastSeenCycleId_ = 0u;
}

}  // namespace orange_sorter::application
