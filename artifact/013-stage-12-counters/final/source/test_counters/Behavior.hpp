#pragma once

#include <Adafruit_SSD1306.h>
#include <Wire.h>

#include <array>
#include <cstring>
#include <limits>
#include <string>
#include <vector>
#include <unity.h>

#include "Oracle.hpp"

namespace counter_test {

inline void expectOledProbe(uint8_t status = 0) {
    TwoWire::Exchange ex;
    ex.address = 0x3C;
    ex.status = status;
    Wire.expected.push_back(ex);
}

inline void assertOledRow(std::size_t row, const char* text) {
    TEST_ASSERT_TRUE(row < test_oled::state.visible.size());
    TEST_ASSERT_EQUAL_STRING(text, test_oled::state.visible[row].value.c_str());
}

inline void test_exhaustive_nine_combinations_across_all_dispositions_against_oracle() {
    const MaturityCategory maturities[3] = {
        MaturityCategory::Mentah,
        MaturityCategory::SetengahMatang,
        MaturityCategory::Matang
    };
    const SizeCategory sizes[3] = {
        SizeCategory::Kecil,
        SizeCategory::Sedang,
        SizeCategory::Besar
    };

    SortingCounters counters;
    ReferenceCounterOracle oracle;
    uint32_t seq = 1u;

    // 9 (Maturity x Size) x 5 dispositions/exit modes = 45 exhaustive cases.
    for (MaturityCategory mat : maturities) {
        for (SizeCategory sz : sizes) {
            const CycleOutcome variants[5] = {
                event_log_test::makeValidSuccessOutcome(seq, seq + 100u, seq * 1000u, mat, sz),
                makeFaultAfterExitOutcome(seq + 1u, seq + 101u, (seq + 1u) * 1000u, mat, sz, true, CycleReason::Interlock),
                makeFaultAfterExitOutcome(seq + 2u, seq + 102u, (seq + 2u) * 1000u, mat, sz, false, CycleReason::Actuator),
                makeFaultBeforeExitWithClassification(seq + 3u, seq + 103u, (seq + 3u) * 1000u, mat, sz, CycleReason::Timeout),
                makeRejectedOutcome(seq + 4u, (seq + 4u) * 1000u, CycleReason::Classification)
            };

            for (unsigned v = 0; v < 5u; ++v) {
                SortingEventRecord ev{};
                TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                        static_cast<uint8_t>(mapOutcomeToEventRecord(variants[v], ev)));

                CounterBucket expectedBucket = CounterBucket::None;
                const CounterError expectedErr = oracle.step(ev, expectedBucket);

                CounterBucket previewBucket = CounterBucket::None;
                TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(expectedErr),
                                        static_cast<uint8_t>(counters.validateCandidate(ev, previewBucket)));
                TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(expectedBucket),
                                        static_cast<uint8_t>(previewBucket));

                CounterUpdate upd{};
                TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(expectedErr),
                                        static_cast<uint8_t>(counters.apply(ev, upd)));
                TEST_ASSERT_TRUE(upd.counted);
                TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(expectedBucket), static_cast<uint8_t>(upd.bucket));
                TEST_ASSERT_EQUAL_UINT32(variants[v].cycleId, upd.cycleId);
                // Honest physical-semantics invariants:
                TEST_ASSERT_FALSE(upd.physicalArrivalConfirmed);
                TEST_ASSERT_EQUAL(v == 0u, upd.completedCycle);
                TEST_ASSERT_EQUAL(v == 1u || v == 2u, upd.faultAfterExit);
                TEST_ASSERT_EQUAL(v <= 2u, upd.confirmedExit);

                oracle.assertMatches(counters);
            }
            seq += 5u;
        }
    }

    // Sanity exact totals across 45 exhaustive cases:
    // Each maturity had 3 sizes x 3 confirmed-exit variants (Success + 2 FaultAfterExit) = 9 per class,
    // and 9 combos x 2 non-exit variants (FaultBeforeExit + Rejected) = 18 invalid.
    const auto snap = counters.snapshot();
    TEST_ASSERT_EQUAL_UINT32(9u, snap.mentahCount);
    TEST_ASSERT_EQUAL_UINT32(9u, snap.setengahMatangCount);
    TEST_ASSERT_EQUAL_UINT32(9u, snap.matangCount);
    TEST_ASSERT_EQUAL_UINT32(18u, snap.invalidCount);
    TEST_ASSERT_EQUAL_UINT32(9u, counters.diagnostics().completedSuccessCycles);
    TEST_ASSERT_EQUAL_UINT32(18u, counters.diagnostics().faultAfterExitCycles);
    TEST_ASSERT_EQUAL_UINT32(27u, counters.diagnostics().confirmedExitCycles);
    TEST_ASSERT_EQUAL_UINT32(18u, counters.diagnostics().rejectedOrFaultBeforeExitCycles);
}

inline void test_fault_before_exit_timeout_invalid_echo_and_mismatched_angle_never_count_category() {
    SortingCounters counters;
    ReferenceCounterOracle oracle;

    // 1. Classification success + route + guide ready, but gate never opened (fault in PositioningGuide/GuideSettling).
    {
        auto o = event_log_test::makeValidSuccessOutcome(1u, 10u, 5'000u, MaturityCategory::Matang, SizeCategory::Besar);
        o.disposition = CycleDisposition::Fault;
        o.reason = CycleReason::Interlock;
        o.openAccepted = false;
        o.commandedOpen = false;
        o.chamberExit = false;
        SortingEventRecord ev{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(o, ev)));
        CounterBucket eb = CounterBucket::None;
        oracle.step(ev, eb);
        CounterUpdate upd{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::Ok),
                                static_cast<uint8_t>(counters.apply(ev, upd)));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterBucket::Invalid), static_cast<uint8_t>(upd.bucket));
        TEST_ASSERT_FALSE(upd.confirmedExit);
        oracle.assertMatches(counters);
    }

    // 2. Timeout during release without confirmed exit -> invalidCount only.
    {
        auto o = makeFaultBeforeExitWithClassification(2u, 11u, 6'000u, MaturityCategory::Mentah, SizeCategory::Kecil,
                                                       CycleReason::Timeout);
        SortingEventRecord ev{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(o, ev)));
        CounterBucket eb = CounterBucket::None;
        oracle.step(ev, eb);
        CounterUpdate upd{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::Ok),
                                static_cast<uint8_t>(counters.apply(ev, upd)));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterBucket::Invalid), static_cast<uint8_t>(upd.bucket));
        oracle.assertMatches(counters);
    }

    // 3. Invalid echo / sensor fault (no measurement).
    {
        CycleOutcome o{};
        o.cycleId = 3u;
        o.attemptId = 12u;
        o.uptimeMs = 7'000u;
        o.disposition = CycleDisposition::Fault;
        o.reason = CycleReason::Sensor;
        SortingEventRecord ev{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(o, ev)));
        CounterBucket eb = CounterBucket::None;
        oracle.step(ev, eb);
        CounterUpdate upd{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::Ok),
                                static_cast<uint8_t>(counters.apply(ev, upd)));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterBucket::Invalid), static_cast<uint8_t>(upd.bucket));
        oracle.assertMatches(counters);
    }

    // 4. Fault with chamberExit=true BUT guideCommandDeg mismatched targetBin (+10 deg != +35 deg):
    // Fail-closed into invalidCount while still recording confirmedExit & faultAfterExit.
    {
        auto o = makeFaultAfterExitOutcome(4u, 13u, 8'000u, MaturityCategory::Matang, SizeCategory::Sedang, true,
                                           CycleReason::Actuator);
        o.guideCommandDeg = 10.0f;  // Not aligned with W3 (+35.0 deg)
        SortingEventRecord ev{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(o, ev)));
        CounterBucket eb = CounterBucket::None;
        oracle.step(ev, eb);
        CounterUpdate upd{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::Ok),
                                static_cast<uint8_t>(counters.apply(ev, upd)));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterBucket::Invalid), static_cast<uint8_t>(upd.bucket));
        TEST_ASSERT_TRUE(upd.confirmedExit);
        TEST_ASSERT_TRUE(upd.faultAfterExit);
        TEST_ASSERT_FALSE(upd.completedCycle);
        oracle.assertMatches(counters);
    }

    // 5. Boundary guide angle tolerance (+35.04 deg accepted vs +35.06 deg fail-closed to Invalid).
    {
        auto oOutside = makeFaultAfterExitOutcome(5u, 14u, 9'000u, MaturityCategory::Matang, SizeCategory::Sedang, true,
                                                  CycleReason::Actuator);
        oOutside.guideCommandDeg = 35.06f;  // Exceeds 0.05 deg tolerance
        SortingEventRecord ev{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(oOutside, ev)));
        CounterBucket eb = CounterBucket::None;
        oracle.step(ev, eb);
        CounterUpdate upd{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::Ok),
                                static_cast<uint8_t>(counters.apply(ev, upd)));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterBucket::Invalid), static_cast<uint8_t>(upd.bucket));
        oracle.assertMatches(counters);
    }
    {
        auto oInside = makeFaultAfterExitOutcome(6u, 15u, 10'000u, MaturityCategory::Matang, SizeCategory::Sedang, true,
                                                 CycleReason::Actuator);
        oInside.guideCommandDeg = 35.04f;  // Within 0.05 deg tolerance
        SortingEventRecord ev{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(oInside, ev)));
        CounterBucket eb = CounterBucket::None;
        oracle.step(ev, eb);
        CounterUpdate upd{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::Ok),
                                static_cast<uint8_t>(counters.apply(ev, upd)));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterBucket::Matang), static_cast<uint8_t>(upd.bucket));
        oracle.assertMatches(counters);
    }

    const auto snap = counters.snapshot();
    TEST_ASSERT_EQUAL_UINT32(0u, snap.mentahCount);
    TEST_ASSERT_EQUAL_UINT32(0u, snap.setengahMatangCount);
    TEST_ASSERT_EQUAL_UINT32(1u, snap.matangCount);
    TEST_ASSERT_EQUAL_UINT32(5u, snap.invalidCount);
}

inline void test_duplicate_stale_out_of_order_invalid_and_sequence_rollover() {
    SortingCounters counters;
    ReferenceCounterOracle oracle;

    // Invalid event rejected with zero mutation and reused output structs cleared.
    {
        SortingEventRecord invalid{};
        CounterBucket dirtyBucket = CounterBucket::Matang;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::InvalidEvent),
                                static_cast<uint8_t>(counters.validateCandidate(invalid, dirtyBucket)));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterBucket::None), static_cast<uint8_t>(dirtyBucket));

        CounterUpdate upd{};
        upd.bucket = CounterBucket::Matang;
        upd.counted = true;
        upd.cycleId = 777u;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::InvalidEvent),
                                static_cast<uint8_t>(counters.apply(invalid, upd)));
        TEST_ASSERT_FALSE(upd.counted);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterBucket::None), static_cast<uint8_t>(upd.bucket));
        TEST_ASSERT_EQUAL_UINT32(0u, upd.cycleId);
        oracle.assertMatches(counters);
    }

    // Valid event at UINT32_MAX - 1.
    constexpr uint32_t kMax = std::numeric_limits<uint32_t>::max();
    auto applyOutcome = [&](const CycleOutcome& o, CounterError expectedErr) {
        SortingEventRecord ev{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(o, ev)));
        CounterBucket eb = CounterBucket::None;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(expectedErr),
                                static_cast<uint8_t>(oracle.step(ev, eb)));
        CounterUpdate upd{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(expectedErr),
                                static_cast<uint8_t>(counters.apply(ev, upd)));
        TEST_ASSERT_EQUAL(expectedErr == CounterError::Ok, upd.counted);
        oracle.assertMatches(counters);
    };

    const auto o1 = event_log_test::makeValidSuccessOutcome(kMax - 1u, 1u, 1'000u, MaturityCategory::Mentah, SizeCategory::Kecil);
    applyOutcome(o1, CounterError::Ok);
    // Exact duplicate rejected.
    applyOutcome(o1, CounterError::DuplicateCycle);
    // Stale / out-of-order earlier ID rejected.
    const auto oStale = event_log_test::makeValidSuccessOutcome(kMax - 2u, 2u, 2'000u, MaturityCategory::Matang, SizeCategory::Besar);
    applyOutcome(oStale, CounterError::StaleOrOutOfOrderCycle);

    // Advance across rollover: UINT32_MAX -> 1 -> 2.
    applyOutcome(event_log_test::makeValidSuccessOutcome(kMax, 3u, 3'000u, MaturityCategory::SetengahMatang, SizeCategory::Sedang),
                 CounterError::Ok);
    applyOutcome(event_log_test::makeValidSuccessOutcome(1u, 4u, 4'000u, MaturityCategory::Matang, SizeCategory::Besar),
                 CounterError::Ok);
    applyOutcome(event_log_test::makeValidSuccessOutcome(2u, 5u, 5'000u, MaturityCategory::Matang, SizeCategory::Kecil),
                 CounterError::Ok);

    // Replay across rollover boundary (UINT32_MAX after 2) rejected as stale/out-of-order.
    applyOutcome(event_log_test::makeValidSuccessOutcome(kMax, 6u, 6'000u, MaturityCategory::Mentah, SizeCategory::Kecil),
                 CounterError::StaleOrOutOfOrderCycle);
    // Replay 1 after 2 rejected as stale/out-of-order; replay 2 rejected as duplicate.
    applyOutcome(event_log_test::makeValidSuccessOutcome(1u, 7u, 7'000u, MaturityCategory::Mentah, SizeCategory::Kecil),
                 CounterError::StaleOrOutOfOrderCycle);
    applyOutcome(event_log_test::makeValidSuccessOutcome(2u, 8u, 8'000u, MaturityCategory::Mentah, SizeCategory::Kecil),
                 CounterError::DuplicateCycle);

    // Exact modular half-range boundary: delta == INT32_MAX accepted; delta == INT32_MAX + 1 stale!
    constexpr uint32_t kHalf = static_cast<uint32_t>(std::numeric_limits<int32_t>::max());
    // Current lastSeenCycleId == 2 -> 2 + kHalf + 1 is StaleOrOutOfOrderCycle.
    applyOutcome(event_log_test::makeValidSuccessOutcome(2u + kHalf + 1u, 9u, 9'000u, MaturityCategory::Mentah, SizeCategory::Kecil),
                 CounterError::StaleOrOutOfOrderCycle);
    // 2 + kHalf has exact delta == INT32_MAX -> accepted!
    applyOutcome(event_log_test::makeValidSuccessOutcome(2u + kHalf, 10u, 10'000u, MaturityCategory::Mentah, SizeCategory::Kecil),
                 CounterError::Ok);
}

inline void test_counter_overflow_saturates_without_wraparound_for_all_four_buckets() {
    constexpr uint32_t kMax = std::numeric_limits<uint32_t>::max();
    const SortingCountersSnapshot nearMax{kMax - 1u, kMax - 1u, kMax - 1u, kMax - 1u};
    SortingCounters counters(nearMax);
    ReferenceCounterOracle oracle(nearMax);

    const CycleOutcome reachMax[4] = {
        event_log_test::makeValidSuccessOutcome(1u, 1u, 1'000u, MaturityCategory::Mentah, SizeCategory::Kecil),
        event_log_test::makeValidSuccessOutcome(2u, 2u, 2'000u, MaturityCategory::SetengahMatang, SizeCategory::Sedang),
        event_log_test::makeValidSuccessOutcome(3u, 3u, 3'000u, MaturityCategory::Matang, SizeCategory::Besar),
        makeRejectedOutcome(4u, 4'000u, CycleReason::Classification)
    };
    for (const auto& o : reachMax) {
        SortingEventRecord ev{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(o, ev)));
        CounterBucket eb = CounterBucket::None;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::Ok),
                                static_cast<uint8_t>(oracle.step(ev, eb)));
        CounterUpdate upd{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::Ok),
                                static_cast<uint8_t>(counters.apply(ev, upd)));
        TEST_ASSERT_TRUE(upd.counted);
        oracle.assertMatches(counters);
    }

    // All 4 buckets are now at UINT32_MAX: every bucket must saturate and return CounterOverflow without wrapping!
    const CycleOutcome overflowAttempts[4] = {
        event_log_test::makeValidSuccessOutcome(5u, 5u, 5'000u, MaturityCategory::Mentah, SizeCategory::Kecil),
        event_log_test::makeValidSuccessOutcome(6u, 6u, 6'000u, MaturityCategory::SetengahMatang, SizeCategory::Sedang),
        event_log_test::makeValidSuccessOutcome(7u, 7u, 7'000u, MaturityCategory::Matang, SizeCategory::Besar),
        makeRejectedOutcome(8u, 8'000u, CycleReason::Presence)
    };
    for (const auto& o : overflowAttempts) {
        SortingEventRecord ev{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(o, ev)));
        CounterBucket eb = CounterBucket::None;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::CounterOverflow),
                                static_cast<uint8_t>(oracle.step(ev, eb)));
        CounterUpdate upd{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::CounterOverflow),
                                static_cast<uint8_t>(counters.apply(ev, upd)));
        TEST_ASSERT_FALSE(upd.counted);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(eb), static_cast<uint8_t>(upd.bucket));
        TEST_ASSERT_EQUAL_UINT32(o.cycleId, upd.cycleId);
        TEST_ASSERT_FALSE(upd.physicalArrivalConfirmed);
        oracle.assertMatches(counters);
    }

    // Standalone SortingCounters::reset() clears overflowDetected and allows cycleId=1 again.
    counters.reset();
    oracle.reset();
    TEST_ASSERT_FALSE(counters.diagnostics().overflowDetected);
    oracle.assertMatches(counters);
    {
        SortingEventRecord ev{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(reachMax[0], ev)));
        CounterBucket eb = CounterBucket::None;
        oracle.step(ev, eb);
        CounterUpdate upd{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::Ok),
                                static_cast<uint8_t>(counters.apply(ev, upd)));
        TEST_ASSERT_TRUE(upd.counted);
        oracle.assertMatches(counters);
    }

    // Verify independent bucket still counts when only one bucket is saturated, AND pipeline stays atomic on overflow.
    event_log_test::FakeSerialSink sink;
    sink.txSpace = 512u;
    SortingOutcomePipeline pipe(sink.port(), {EventLogFormat::CsvRow, 64u, false}, {kMax, 0u, 0u, 0u});

    const auto ovRes = pipe.ingest(event_log_test::makeValidSuccessOutcome(1u, 1u, 1'000u, MaturityCategory::Mentah, SizeCategory::Kecil));
    TEST_ASSERT_TRUE(ovRes.consumedOutcome);
    TEST_ASSERT_FALSE(ovRes.logAccepted);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::CounterOverflow),
                            static_cast<uint8_t>(ovRes.counterError));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(ovRes.logError));
    TEST_ASSERT_FALSE(ovRes.counterUpdate.counted);
    TEST_ASSERT_EQUAL_UINT32(kMax, pipe.countersSnapshot().mentahCount);
    TEST_ASSERT_TRUE(pipe.counterDiagnostics().overflowDetected);
    // Atomic consistency: logger did not advance or drift on overflow.
    TEST_ASSERT_FALSE(pipe.hasPendingLog());
    TEST_ASSERT_EQUAL_UINT32(0u, pipe.logger().emittedCount());
    TEST_ASSERT_EQUAL_UINT32(0u, pipe.logger().lastAcceptedCycleId());

    // Non-saturated bucket (Matang) still increments normally with same cycleId=1!
    const auto okRes = pipe.ingest(event_log_test::makeValidSuccessOutcome(1u, 1u, 2'000u, MaturityCategory::Matang, SizeCategory::Besar));
    TEST_ASSERT_TRUE(okRes.logAccepted);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::Ok), static_cast<uint8_t>(okRes.counterError));
    TEST_ASSERT_TRUE(okRes.counterUpdate.counted);
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().matangCount);
    TEST_ASSERT_EQUAL_UINT32(kMax, pipe.countersSnapshot().mentahCount);
}

inline void test_snapshot_immutability_repeated_reads_and_reset_restart_semantics() {
    event_log_test::FakeSerialSink sink;
    sink.txSpace = 512u;
    SortingOutcomePipeline pipe(sink.port(), {EventLogFormat::CsvRow, 64u, false});

    const auto r1 = pipe.ingest(event_log_test::makeValidSuccessOutcome(1u, 1u, 1'000u, MaturityCategory::Matang, SizeCategory::Besar));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::Ok), static_cast<uint8_t>(r1.counterError));

    // Repeated reads match and mutating returned snapshot copy has zero effect on owner state.
    auto snapCopy1 = pipe.countersSnapshot();
    const auto snapCopy2 = pipe.countersSnapshot();
    TEST_ASSERT_EQUAL_MEMORY(&snapCopy1, &snapCopy2, sizeof(SortingCountersSnapshot));
    snapCopy1.matangCount = 9999u;
    snapCopy1.mentahCount = 8888u;
    snapCopy1.invalidCount = 7777u;
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().matangCount);
    TEST_ASSERT_EQUAL_UINT32(0u, pipe.countersSnapshot().mentahCount);
    TEST_ASSERT_EQUAL_UINT32(0u, pipe.countersSnapshot().invalidCount);

    auto viewCopy = pipe.displayView();
    viewCopy.counters.matangCount = 555u;
    viewCopy.dirty = false;
    TEST_ASSERT_EQUAL_UINT32(555u, viewCopy.counters.matangCount);
    TEST_ASSERT_FALSE(viewCopy.dirty);
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.displayView().counters.matangCount);
    TEST_ASSERT_TRUE(pipe.displayView().dirty);

    // Reset clears counters, logger, and display state atomically; restart from cycleId=1 succeeds.
    pipe.resetSession();
    TEST_ASSERT_EQUAL_UINT32(0u, pipe.countersSnapshot().matangCount);
    TEST_ASSERT_FALSE(pipe.counters().hasSeenCycle());
    TEST_ASSERT_EQUAL_UINT32(0u, pipe.counters().lastSeenCycleId());
    TEST_ASSERT_EQUAL_UINT32(0u, pipe.logger().emittedCount());
    TEST_ASSERT_FALSE(pipe.displayView().lastEvent.has_value());
    TEST_ASSERT_FALSE(pipe.displayView().dirty);
    TEST_ASSERT_EQUAL_UINT32(0u, pipe.displayView().snapshotVersion);

    sink.written.clear();
    sink.txSpace = 512u;
    const auto rRestart = pipe.ingest(event_log_test::makeValidSuccessOutcome(1u, 1u, 500u, MaturityCategory::Mentah, SizeCategory::Kecil));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::Ok), static_cast<uint8_t>(rRestart.counterError));
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().mentahCount);
    TEST_ASSERT_EQUAL_UINT32(0u, pipe.countersSnapshot().matangCount);
}

inline void test_pipeline_backpressure_partial_writes_retries_and_no_double_counting() {
    // Invalid config fails closed without touching state.
    {
        event_log_test::FakeSerialSink sink;
        SortingOutcomePipeline bad(sink.port(), {EventLogFormat::CsvRow, 0u, false});
        const auto res = bad.ingest(event_log_test::makeValidSuccessOutcome(1u));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::InvalidConfig),
                                static_cast<uint8_t>(res.logError));
        TEST_ASSERT_EQUAL_UINT32(0u, bad.countersSnapshot().matangCount);
    }

    event_log_test::FakeSerialSink sink;
    sink.forceWriteCap = 9u;
    sink.txSpace = 16u;
    SortingOutcomePipeline pipe(sink.port(), {EventLogFormat::CsvRow, 16u, false});

    const auto o1 = event_log_test::makeValidSuccessOutcome(1u, 10u, 5'000u, MaturityCategory::Matang, SizeCategory::Sedang);
    const auto res1 = pipe.ingest(o1);
    TEST_ASSERT_TRUE(res1.consumedOutcome);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::Ok), static_cast<uint8_t>(res1.counterError));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::PartialWrite), static_cast<uint8_t>(res1.logError));
    TEST_ASSERT_TRUE(pipe.hasPendingLog());
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().matangCount);

    // Busy on ingest while pending -> not consumed, counterError Ok, zero counter change.
    const auto busyRes = pipe.ingest(event_log_test::makeValidSuccessOutcome(2u, 11u, 6'000u));
    TEST_ASSERT_FALSE(busyRes.consumedOutcome);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::Ok), static_cast<uint8_t>(busyRes.counterError));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Busy), static_cast<uint8_t>(busyRes.logError));
    TEST_ASSERT_FALSE(busyRes.counterUpdate.counted);
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().matangCount);

    // Serial unavailable, full buffer, and SinkError retries NEVER re-increment counters!
    sink.isReady = false;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::SinkUnavailable),
                            static_cast<uint8_t>(pipe.pumpLogger()));
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().matangCount);

    sink.isReady = true;
    sink.txSpace = 0u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::PartialWrite),
                            static_cast<uint8_t>(pipe.pumpLogger()));
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().matangCount);

    sink.txSpace = 32u;
    sink.failNextWriteZero = true;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::SinkError),
                            static_cast<uint8_t>(pipe.pumpLogger()));
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().matangCount);

    sink.corruptWriteOversize = true;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::SinkError),
                            static_cast<uint8_t>(pipe.pumpLogger()));
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().matangCount);

    // Complete partial streaming via repeated pumpLogger() retries.
    unsigned retries = 0;
    while (pipe.hasPendingLog() && retries < 64u) {
        sink.txSpace = 32u;
        const auto err = pipe.pumpLogger();
        TEST_ASSERT_TRUE(err == EventLogError::PartialWrite || err == EventLogError::Ok);
        // Invariant: counter stays strictly 1 on every retry!
        TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().matangCount);
        ++retries;
    }
    TEST_ASSERT_FALSE(pipe.hasPendingLog());
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.logger().emittedCount());
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.counters().diagnostics().totalAccountedCycles);

    const std::string expected1 = event_log_test::buildExpectedGoldenCsvRow(
        1u, 10u, 5'000u, "SUCCESS", "NONE",
        o1.measurement->color, o1.measurement->size,
        "SEDANG", "MATANG", "STANDAR", "W3_MATANG", 35.0f,
        true, true, true, 42u, "SYNTHETIC", "RULE_BASELINE_v1");
    TEST_ASSERT_EQUAL_STRING(expected1.c_str(), sink.written.c_str());

    // Duplicate ingest rejected atomically (neither counter nor logger mutates).
    const auto dupRes = pipe.ingest(o1);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::DuplicateCycle),
                            static_cast<uint8_t>(dupRes.counterError));
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().matangCount);
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.logger().emittedCount());

    // Explicit discardPendingLog() preserves accounted count and duplicate protection.
    sink.txSpace = 16u;
    const auto o2 = makeRejectedOutcome(2u, 7'000u, CycleReason::Presence);
    const auto res2 = pipe.ingest(o2);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::Ok), static_cast<uint8_t>(res2.counterError));
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().invalidCount);
    TEST_ASSERT_TRUE(pipe.hasPendingLog());
    pipe.discardPendingLog();
    TEST_ASSERT_FALSE(pipe.hasPendingLog());
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().invalidCount);
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.logger().emittedCount());
    const auto dup2 = pipe.ingest(o2);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::DuplicateCycle),
                            static_cast<uint8_t>(dup2.counterError));
}

inline void test_fixed_seed_randomized_2500_step_sequence_against_reference_oracle() {
    uint32_t rng = 0xEC010012u;
    auto nextRand = [&]() -> uint32_t {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return rng;
    };

    event_log_test::FakeSerialSink sink;
    SortingOutcomePipeline pipe(sink.port(), {EventLogFormat::CsvRow, 32u, false});
    ReferenceCounterOracle oracle;
    uint32_t nextCycleId = std::numeric_limits<uint32_t>::max() - 25u;  // Force early rollover!
    uint32_t attemptId = 1u;
    uint32_t uptimeMs = 1'000u;
    uint32_t lastValidCycleId = 0u;

    const MaturityCategory mats[3] = {
        MaturityCategory::Mentah, MaturityCategory::SetengahMatang, MaturityCategory::Matang
    };
    const SizeCategory sizes[3] = {
        SizeCategory::Kecil, SizeCategory::Sedang, SizeCategory::Besar
    };

    for (unsigned step = 0; step < 2'500u; ++step) {
        uptimeMs += 500u;
        const uint32_t roll = nextRand() % 100u;

        // Randomize sink availability / TX headroom / partial writes / transient error.
        sink.isReady = (nextRand() % 10u) != 0u;
        sink.txSpace = (nextRand() % 6u == 0u) ? 0u : static_cast<std::size_t>(16u + (nextRand() % 128u));
        sink.forceWriteCap = (nextRand() % 3u == 0u) ? std::optional<std::size_t>(1u + (nextRand() % 24u)) : std::nullopt;
        sink.failNextWriteZero = (nextRand() % 25u == 0u);

        if (pipe.hasPendingLog()) {
            const auto err = pipe.pumpLogger();
            TEST_ASSERT_TRUE(err == EventLogError::Ok || err == EventLogError::PartialWrite ||
                             err == EventLogError::SinkUnavailable || err == EventLogError::SinkError);
            // Retry MUST NEVER alter counters!
            oracle.assertMatches(pipe.counters());
            const uint32_t accounted = pipe.counters().diagnostics().totalAccountedCycles;
            const uint32_t loggedOrQueued = pipe.logger().emittedCount() + (pipe.logger().hasPendingRecord() ? 1u : 0u);
            TEST_ASSERT_EQUAL_UINT32(accounted, loggedOrQueued);
            continue;
        }

        // Occasional full session reset (~1%).
        if (roll == 0u) {
            pipe.resetSession();
            oracle.reset();
            sink.written.clear();
            nextCycleId = 1u;
            lastValidCycleId = 0u;
            oracle.assertMatches(pipe.counters());
            continue;
        }

        // Pick outcome scenario.
        CycleOutcome o{};
        const MaturityCategory m = mats[nextRand() % 3u];
        const SizeCategory s = sizes[nextRand() % 3u];
        bool expectInvalid = false;

        if (roll < 45u) {
            o = event_log_test::makeValidSuccessOutcome(nextCycleId, attemptId++, uptimeMs, m, s);
        } else if (roll < 60u) {
            o = makeFaultAfterExitOutcome(nextCycleId, attemptId++, uptimeMs, m, s, (nextRand() & 1u) != 0u, CycleReason::Stop);
        } else if (roll < 72u) {
            o = makeFaultBeforeExitWithClassification(nextCycleId, attemptId++, uptimeMs, m, s, CycleReason::Timeout);
        } else if (roll < 82u) {
            o = makeRejectedOutcome(nextCycleId, uptimeMs, CycleReason::Classification);
        } else if (roll < 89u && lastValidCycleId != 0u) {
            // Exact duplicate of last accepted cycle.
            o = event_log_test::makeValidSuccessOutcome(lastValidCycleId, attemptId++, uptimeMs, m, s);
        } else if (roll < 95u && lastValidCycleId != 0u) {
            // Stale / out-of-order cycleId (behind lastValidCycleId by 1..5, avoiding 0).
            uint32_t staleId = lastValidCycleId - (1u + (nextRand() % 5u));
            if (staleId == 0u) staleId = std::numeric_limits<uint32_t>::max();
            o = event_log_test::makeValidSuccessOutcome(staleId, attemptId++, uptimeMs, m, s);
        } else {
            // Corrupted invalid outcome (e.g., incomplete measurement or cycleId==0).
            o = event_log_test::makeValidSuccessOutcome(nextCycleId, attemptId++, uptimeMs, m, s);
            if (nextRand() & 1u) {
                o.measurement->complete = false;
            } else {
                o.cycleId = 0u;
            }
            expectInvalid = true;
        }

        const auto res = pipe.ingest(o);
        if (expectInvalid) {
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::InvalidEvent),
                                    static_cast<uint8_t>(res.counterError));
            TEST_ASSERT_FALSE(res.counterUpdate.counted);
        } else {
            SortingEventRecord ev{};
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                    static_cast<uint8_t>(mapOutcomeToEventRecord(o, ev)));
            CounterBucket eb = CounterBucket::None;
            const CounterError expectedErr = oracle.step(ev, eb);
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(expectedErr),
                                    static_cast<uint8_t>(res.counterError));
            if (expectedErr == CounterError::Ok) {
                lastValidCycleId = o.cycleId;
                nextCycleId = (nextCycleId == std::numeric_limits<uint32_t>::max()) ? 1u : (nextCycleId + 1u);
            }
        }

        oracle.assertMatches(pipe.counters());
        const uint32_t accounted = pipe.counters().diagnostics().totalAccountedCycles;
        const uint32_t loggedOrQueued = pipe.logger().emittedCount() + (pipe.logger().hasPendingRecord() ? 1u : 0u);
        TEST_ASSERT_EQUAL_UINT32(accounted, loggedOrQueued);
    }

    // Drain any final pending log and verify every emitted CSV row parses cleanly with 24 columns.
    sink.isReady = true;
    sink.forceWriteCap.reset();
    sink.failNextWriteZero = false;
    while (pipe.hasPendingLog()) {
        sink.txSpace = 512u;
        pipe.pumpLogger();
    }
    oracle.assertMatches(pipe.counters());
    TEST_ASSERT_EQUAL_UINT32(pipe.counters().diagnostics().totalAccountedCycles, pipe.logger().emittedCount());

    std::size_t pos = 0;
    uint32_t parsedRows = 0;
    while (pos < sink.written.size()) {
        const std::size_t nl = sink.written.find('\n', pos);
        TEST_ASSERT_TRUE(nl != std::string::npos);
        const auto parsed = event_log_test::parseSingleCsvRow(sink.written.c_str() + pos, nl - pos + 1u);
        TEST_ASSERT_TRUE(parsed.ok);
        TEST_ASSERT_EQUAL_UINT(kEventCsvColumnCount, parsed.fields.size());
        ++parsedRows;
        pos = nl + 1u;
    }
    TEST_ASSERT_EQUAL_UINT32(pipe.logger().emittedCount(), parsedRows);
}

inline void test_oled_sync_option_a_phase_guard_snapshot_consistency_and_display_failures() {
    Wire = {};
    test_oled::state = {};

    // 1. Exhaustive Option A state + bus guard check across all 15 SystemState values x sensorBusIdle {false, true}.
    const SystemState allowedWhenBusIdle[2] = {SystemState::Hold, SystemState::Fault};
    const SystemState alwaysForbidden[13] = {
        SystemState::Uninitialized, SystemState::Idle, SystemState::FruitDetected, SystemState::Measuring,
        SystemState::Classifying, SystemState::PositioningGuide, SystemState::GuideSettling,
        SystemState::ReleasingFruit, SystemState::WaitingSettle, SystemState::ClosingGate,
        SystemState::WaitingClearance, SystemState::ReturningGuide, SystemState::LoggingAndReset
    };
    for (SystemState st : allowedWhenBusIdle) {
        TEST_ASSERT_TRUE(SortingOutcomePipeline::canFlushFullDisplay(st, true));
        TEST_ASSERT_FALSE(SortingOutcomePipeline::canFlushFullDisplay(st, false));
    }
    for (SystemState st : alwaysForbidden) {
        TEST_ASSERT_FALSE(SortingOutcomePipeline::canFlushFullDisplay(st, true));
        TEST_ASSERT_FALSE(SortingOutcomePipeline::canFlushFullDisplay(st, false));
    }

    event_log_test::FakeSerialSink sink;
    sink.txSpace = 512u;
    SortingOutcomePipeline pipe(sink.port(), {EventLogFormat::CsvRow, 128u, false});

    // Sync before any event does nothing even in Hold with bus idle.
    Display display;
    {
        bool flushed = true;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                                static_cast<uint8_t>(pipe.syncDisplayIfAllowed(display, SystemState::Hold, true, false, flushed)));
        TEST_ASSERT_FALSE(flushed);
    }

    // Ingest one Matang+Kecil (W3 Ekonomis) success.
    const auto o1 = event_log_test::makeValidSuccessOutcome(1u, 10u, 5'000u, MaturityCategory::Matang, SizeCategory::Kecil, 102.0f, 54.0f);
    pipe.ingest(o1);
    TEST_ASSERT_TRUE(pipe.displayView().dirty);
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.displayView().snapshotVersion);
    TEST_ASSERT_EQUAL_UINT32(0u, pipe.displayView().syncedSnapshotVersion);

    // Uninitialized Display returns NotInitialized, preserves dirty, and never mutates counters.
    {
        bool flushed = true;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::NotInitialized),
                                static_cast<uint8_t>(pipe.syncDisplayIfAllowed(display, SystemState::Hold, true, false, flushed)));
        TEST_ASSERT_FALSE(flushed);
        TEST_ASSERT_TRUE(pipe.displayView().dirty);
        TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().matangCount);
    }

    expectOledProbe();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok), static_cast<uint8_t>(display.begin()));
    const unsigned initialFlushes = test_oled::state.flushes;

    // All 13 running/armed states (including Idle!) AND Hold/Fault with busy sensor bus MUST defer full OLED flush!
    for (SystemState st : alwaysForbidden) {
        bool flushed = true;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                                static_cast<uint8_t>(pipe.syncDisplayIfAllowed(display, st, true, false, flushed)));
        TEST_ASSERT_FALSE(flushed);
        TEST_ASSERT_TRUE(pipe.displayView().dirty);
    }
    for (SystemState st : allowedWhenBusIdle) {
        bool flushed = true;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                                static_cast<uint8_t>(pipe.syncDisplayIfAllowed(display, st, false, false, flushed)));
        TEST_ASSERT_FALSE(flushed);
        TEST_ASSERT_TRUE(pipe.displayView().dirty);
    }
    TEST_ASSERT_EQUAL_UINT(initialFlushes, test_oled::state.flushes);
    TEST_ASSERT_TRUE(Wire.expected.empty());

    // Now in Hold with sensorBusIdle=true -> flush executes and renders exact SortingRecord + SortingCountersSnapshot.
    expectOledProbe();
    bool flushed = false;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(pipe.syncDisplayIfAllowed(display, SystemState::Hold, true, false, flushed)));
    TEST_ASSERT_TRUE(flushed);
    TEST_ASSERT_FALSE(pipe.displayView().dirty);
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.displayView().syncedSnapshotVersion);
    TEST_ASSERT_TRUE(pipe.displayView().lastSyncedOnline.has_value() && !*pipe.displayView().lastSyncedOnline);
    TEST_ASSERT_EQUAL_UINT(initialFlushes + 1u, test_oled::state.flushes);
    assertOledRow(0, "[OFFLINE]");
    assertOledRow(2, "D:5.40 cm G:Ekonomis");
    assertOledRow(3, "C:Matang U:Kecil");
    assertOledRow(4, "S1:lepas S2:+35.0deg");
    assertOledRow(5, "W1 W2 / W3 INVALID");
    assertOledRow(6, "0 0");
    assertOledRow(7, "1 0");

    // Repeated sync while clean and same isOnline does zero I2C work.
    flushed = true;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(pipe.syncDisplayIfAllowed(display, SystemState::Hold, true, false, flushed)));
    TEST_ASSERT_FALSE(flushed);
    TEST_ASSERT_EQUAL_UINT(initialFlushes + 1u, test_oled::state.flushes);

    // I-01: Flipping isOnline (false -> true) while !displayDirty_ MUST re-flush OLED with [ONLINE]!
    expectOledProbe();
    flushed = false;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(pipe.syncDisplayIfAllowed(display, SystemState::Hold, true, true, flushed)));
    TEST_ASSERT_TRUE(flushed);
    assertOledRow(0, "[ONLINE]");
    TEST_ASSERT_TRUE(*pipe.displayView().lastSyncedOnline);

    // Display failure (I2C NACK) on isOnline flip (true -> false) preserves old lastSyncedOnline until recovery!
    expectOledProbe(2u);  // Address NACK -> RenderFailed
    flushed = true;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::RenderFailed),
                            static_cast<uint8_t>(pipe.syncDisplayIfAllowed(display, SystemState::Fault, true, false, flushed)));
    TEST_ASSERT_FALSE(flushed);
    TEST_ASSERT_TRUE(*pipe.displayView().lastSyncedOnline);  // Still true, so retry will flush [OFFLINE]

    // Re-init Display and flush new Rejected event in Fault (sensorBusIdle=true) with [OFFLINE].
    while (pipe.hasPendingLog()) {
        sink.txSpace = 512u;
        pipe.pumpLogger();
    }
    pipe.ingest(makeRejectedOutcome(2u, 6'000u, CycleReason::Presence));
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().invalidCount);
    expectOledProbe();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok), static_cast<uint8_t>(display.begin()));
    expectOledProbe();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(pipe.syncDisplayIfAllowed(display, SystemState::Fault, true, false, flushed)));
    TEST_ASSERT_TRUE(flushed);
    TEST_ASSERT_FALSE(pipe.displayView().dirty);
    assertOledRow(0, "[OFFLINE]");
    assertOledRow(1, "RGB --");
    assertOledRow(4, "S1:belum S2:--");
    assertOledRow(6, "0 0");
    assertOledRow(7, "1 1");
}

inline void test_rejects_impossible_rejected_with_gate_or_exit_flags() {
    // C-02: CycleDisposition::Rejected MUST NEVER accept openAccepted, commandedOpen, or chamberExit.
    const auto base = event_log_test::makeValidSuccessOutcome(1u, 10u, 5'000u, MaturityCategory::Matang, SizeCategory::Besar);

    // Variant 1: Rejected with openAccepted=true, commandedOpen=true, chamberExit=true.
    auto v1 = base;
    v1.disposition = CycleDisposition::Rejected;
    v1.reason = CycleReason::Presence;
    // Variant 2: Rejected with openAccepted=true, commandedOpen=false, chamberExit=true.
    auto v2 = v1;
    v2.commandedOpen = false;
    // Variant 3: Rejected with openAccepted=true, commandedOpen=false, chamberExit=false.
    auto v3 = v1;
    v3.commandedOpen = false;
    v3.chamberExit = false;

    const CycleOutcome variants[3] = {v1, v2, v3};
    for (const auto& bad : variants) {
        SortingEventRecord ev{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(bad, ev)));

        SortingCounters counters;
        ReferenceCounterOracle oracle;
        CounterBucket eb = CounterBucket::None;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::InvalidEvent),
                                static_cast<uint8_t>(oracle.step(ev, eb)));

        CounterUpdate upd{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::InvalidEvent),
                                static_cast<uint8_t>(counters.apply(ev, upd)));
        TEST_ASSERT_FALSE(upd.counted);
        oracle.assertMatches(counters);

        // Also rejected atomically through SortingOutcomePipeline::ingest() (neither counter nor logger mutates).
        event_log_test::FakeSerialSink sink;
        sink.txSpace = 512u;
        SortingOutcomePipeline pipe(sink.port(), {EventLogFormat::CsvRow, 64u, false});
        const auto res = pipe.ingest(bad);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::InvalidEvent),
                                static_cast<uint8_t>(res.counterError));
        TEST_ASSERT_FALSE(res.logAccepted);
        TEST_ASSERT_EQUAL_UINT32(0u, pipe.countersSnapshot().matangCount);
        TEST_ASSERT_EQUAL_UINT32(0u, pipe.logger().emittedCount());
    }
}

}  // namespace counter_test
