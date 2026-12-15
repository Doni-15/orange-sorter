#pragma once

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <unity.h>

#include "../test_event_logging/Oracle.hpp"
#include "application/SortingCounters.hpp"
#include "application/SortingOutcomePipeline.hpp"

namespace counter_test {

using namespace orange_sorter;
using namespace orange_sorter::application;
using namespace orange_sorter::hardware;
using namespace orange_sorter::models;

// Independent reference counter oracle derived directly from Stage 12 specification
// (zero shared implementation logic with SortingCounters.cpp / SortingOutcomePipeline.cpp / SortingActuator.cpp).
struct ReferenceCounterOracle {
    uint32_t mentah = 0u;
    uint32_t setengahMatang = 0u;
    uint32_t matang = 0u;
    uint32_t invalid = 0u;
    uint64_t totalAccounted = 0u;
    uint64_t confirmedExits = 0u;
    uint64_t completedSuccesses = 0u;
    uint64_t faultAfterExits = 0u;
    uint64_t rejectedOrFaultBeforeExits = 0u;
    bool overflowDetected = false;
    bool hasSeen = false;
    uint32_t lastCycleId = 0u;

    explicit ReferenceCounterOracle(SortingCountersSnapshot initial = {})
        : mentah(initial.mentahCount),
          setengahMatang(initial.setengahMatangCount),
          matang(initial.matangCount),
          invalid(initial.invalidCount) {}

    void reset() {
        *this = ReferenceCounterOracle{};
    }

    static std::optional<float> specAngleForBin(TargetBin bin) {
        switch (bin) {
            case TargetBin::W1_Mentah: return -35.0f;
            case TargetBin::W2_SetengahMatang: return 0.0f;
            case TargetBin::W3_Matang: return 35.0f;
            default: return std::nullopt;
        }
    }

    static bool independentEventValid(const SortingEventRecord& ev) {
        const auto& rec = ev.record;
        if (rec.sequenceId == 0u || rec.timestampIso[0] != '\0' || rec.syncedToCloud ||
            rec.gateReleased != (ev.commandedOpen && ev.chamberExit)) {
            return false;
        }
        if (ev.disposition != CycleDisposition::Success &&
            ev.disposition != CycleDisposition::Rejected &&
            ev.disposition != CycleDisposition::Fault) {
            return false;
        }
        if (ev.disposition == CycleDisposition::Success && ev.reason != CycleReason::None) {
            return false;
        }
        if (ev.disposition != CycleDisposition::Success && ev.reason == CycleReason::None) {
            return false;
        }
        if (ev.disposition == CycleDisposition::Rejected &&
            (ev.openAccepted || ev.commandedOpen || ev.chamberExit)) {
            return false;
        }
        if ((ev.commandedOpen || ev.chamberExit) && !ev.openAccepted) {
            return false;
        }
        if (ev.hasMeasurement && (!rec.measurement.complete || !rec.measurement.color.valid ||
                                  !rec.measurement.size.valid || !std::isfinite(rec.measurement.size.estimatedDiameterMm) ||
                                  rec.measurement.size.estimatedDiameterMm <= 0.0f)) {
            return false;
        }
        if (ev.hasGuideCommandDeg && !std::isfinite(rec.servoS2AngleDeg)) {
            return false;
        }
        if (!ev.hasGuideCommandDeg && !std::isnan(rec.servoS2AngleDeg)) {
            return false;
        }
        if (ev.disposition == CycleDisposition::Success) {
            if (!ev.attemptId || !ev.hasMeasurement || !ev.hasClassification || !ev.hasRoute ||
                !ev.hasGuideCommandDeg || !ev.openAccepted || !ev.commandedOpen || !ev.chamberExit) {
                return false;
            }
            const auto expectedDeg = specAngleForBin(rec.classification.targetBin);
            if (!expectedDeg || std::fabs(rec.servoS2AngleDeg - *expectedDeg) > 0.05f) {
                return false;
            }
        }
        return true;
    }

    CounterError step(const SortingEventRecord& ev, CounterBucket& expectedBucket) {
        expectedBucket = CounterBucket::None;
        if (!independentEventValid(ev)) {
            return CounterError::InvalidEvent;
        }
        if (hasSeen) {
            const uint32_t delta = ev.record.sequenceId - lastCycleId;
            if (delta == 0u) {
                return CounterError::DuplicateCycle;
            }
            if (delta > static_cast<uint32_t>(std::numeric_limits<int32_t>::max())) {
                return CounterError::StaleOrOutOfOrderCycle;
            }
        }

        const bool isConfirmedExit =
            (ev.disposition == CycleDisposition::Success || ev.disposition == CycleDisposition::Fault) &&
            ev.openAccepted && ev.chamberExit;
        bool validCategoryRoute = false;
        CounterBucket catBucket = CounterBucket::Invalid;
        if (isConfirmedExit && ev.hasMeasurement && ev.hasClassification &&
            ev.hasRoute && ev.hasGuideCommandDeg) {
            const auto bin = ev.record.classification.targetBin;
            const auto mat = ev.record.classification.maturity;
            const auto expectedDeg = specAngleForBin(bin);
            if (expectedDeg && std::fabs(ev.record.servoS2AngleDeg - *expectedDeg) <= 0.05f) {
                if (bin == TargetBin::W1_Mentah && mat == MaturityCategory::Mentah) {
                    catBucket = CounterBucket::Mentah;
                    validCategoryRoute = true;
                } else if (bin == TargetBin::W2_SetengahMatang && mat == MaturityCategory::SetengahMatang) {
                    catBucket = CounterBucket::SetengahMatang;
                    validCategoryRoute = true;
                } else if (bin == TargetBin::W3_Matang && mat == MaturityCategory::Matang) {
                    catBucket = CounterBucket::Matang;
                    validCategoryRoute = true;
                }
            }
        }

        expectedBucket = validCategoryRoute ? catBucket : CounterBucket::Invalid;
        uint32_t* target = nullptr;
        switch (expectedBucket) {
            case CounterBucket::Mentah: target = &mentah; break;
            case CounterBucket::SetengahMatang: target = &setengahMatang; break;
            case CounterBucket::Matang: target = &matang; break;
            case CounterBucket::Invalid: target = &invalid; break;
            default: return CounterError::InvalidEvent;
        }

        if (*target == std::numeric_limits<uint32_t>::max()) {
            overflowDetected = true;
            return CounterError::CounterOverflow;
        }

        ++(*target);
        ++totalAccounted;
        if (isConfirmedExit) {
            ++confirmedExits;
            if (ev.disposition == CycleDisposition::Success) {
                ++completedSuccesses;
            } else if (ev.disposition == CycleDisposition::Fault) {
                ++faultAfterExits;
            }
        } else {
            ++rejectedOrFaultBeforeExits;
        }
        hasSeen = true;
        lastCycleId = ev.record.sequenceId;
        return CounterError::Ok;
    }

    void assertMatches(const SortingCounters& actual) const {
        const auto snap = actual.snapshot();
        const auto diag = actual.diagnostics();
        TEST_ASSERT_EQUAL_UINT32(mentah, snap.mentahCount);
        TEST_ASSERT_EQUAL_UINT32(setengahMatang, snap.setengahMatangCount);
        TEST_ASSERT_EQUAL_UINT32(matang, snap.matangCount);
        TEST_ASSERT_EQUAL_UINT32(invalid, snap.invalidCount);
        TEST_ASSERT_TRUE(totalAccounted == diag.totalAccountedCycles);
        TEST_ASSERT_TRUE(confirmedExits == diag.confirmedExitCycles);
        TEST_ASSERT_TRUE(completedSuccesses == diag.completedSuccessCycles);
        TEST_ASSERT_TRUE(faultAfterExits == diag.faultAfterExitCycles);
        TEST_ASSERT_TRUE(rejectedOrFaultBeforeExits == diag.rejectedOrFaultBeforeExitCycles);
        // Exact conservation invariants checked on every assertion.
        TEST_ASSERT_TRUE(diag.totalAccountedCycles ==
                         diag.confirmedExitCycles + diag.rejectedOrFaultBeforeExitCycles);
        TEST_ASSERT_TRUE(diag.confirmedExitCycles ==
                         diag.completedSuccessCycles + diag.faultAfterExitCycles);
        TEST_ASSERT_EQUAL(overflowDetected, diag.overflowDetected);
        TEST_ASSERT_EQUAL(hasSeen, actual.hasSeenCycle());
        TEST_ASSERT_EQUAL_UINT32(lastCycleId, actual.lastSeenCycleId());
        const uint64_t expectedTotal = static_cast<uint64_t>(mentah) + setengahMatang + matang + invalid;
        TEST_ASSERT_TRUE(expectedTotal == actual.totalCount());
    }
};

inline CycleOutcome makeFaultBeforeExitWithClassification(
    uint32_t cycleId, uint32_t attemptId, uint32_t uptimeMs,
    MaturityCategory mat, SizeCategory size, CycleReason reason = CycleReason::Timeout
) {
    auto o = event_log_test::makeValidSuccessOutcome(cycleId, attemptId, uptimeMs, mat, size);
    o.disposition = CycleDisposition::Fault;
    o.reason = reason;
    o.openAccepted = true;
    o.commandedOpen = true;
    o.chamberExit = false;
    return o;
}

inline CycleOutcome makeFaultAfterExitOutcome(
    uint32_t cycleId, uint32_t attemptId, uint32_t uptimeMs,
    MaturityCategory mat, SizeCategory size,
    bool commandedOpen = true, CycleReason reason = CycleReason::Stop
) {
    auto o = event_log_test::makeValidSuccessOutcome(cycleId, attemptId, uptimeMs, mat, size);
    o.disposition = CycleDisposition::Fault;
    o.reason = reason;
    o.openAccepted = true;
    o.commandedOpen = commandedOpen;
    o.chamberExit = true;
    return o;
}

inline CycleOutcome makeRejectedOutcome(
    uint32_t cycleId, uint32_t uptimeMs, CycleReason reason = CycleReason::Classification
) {
    CycleOutcome o{};
    o.cycleId = cycleId;
    o.uptimeMs = uptimeMs;
    o.disposition = CycleDisposition::Rejected;
    o.reason = reason;
    return o;
}

}  // namespace counter_test
