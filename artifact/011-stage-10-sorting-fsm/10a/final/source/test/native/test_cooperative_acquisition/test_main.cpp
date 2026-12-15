#include <unity.h>

#include "application/AcquisitionTiming.hpp"

#include "ColorChecks.hpp"
#include "PipelineChecks.hpp"

using namespace orange_sorter::application;
using namespace cooperative_test;

void setUp() {}
void tearDown() {}

void test_guard_duration_and_gap_boundaries() {
    constexpr MeasurementHold safe{true, true, true};
    for (uint32_t duration : {3999u, 4000u, 4001u, 7999u, 8000u, 8001u}) {
        AcquisitionTiming timing;
        TEST_ASSERT_TRUE(timing.begin(UINT32_MAX - 100u, true, safe) == TickTiming::Healthy);
        const auto expected = duration <= 4000u ? TickTiming::Healthy :
                              duration <= 8000u ? TickTiming::Contain : TickTiming::Overrun;
        TEST_ASSERT_TRUE(timing.finish(UINT32_MAX - 100u + duration, true, safe) == expected);
    }
    for (uint32_t gap : {4999u, 5000u, 5001u, 9999u, 10000u, 10001u}) {
        AcquisitionTiming timing;
        timing.begin(10, true, safe);
        const auto expected = gap <= 5000u ? TickTiming::Healthy :
                              gap <= 10000u ? TickTiming::Contain : TickTiming::Overrun;
        TEST_ASSERT_TRUE(timing.begin(10 + gap, true, safe) == expected);
    }
}

void test_guard_never_extends_unprotected_or_cross_phase_ticks() {
    constexpr MeasurementHold safe{true, true, true};
    for (unsigned mask = 0; mask < 7; ++mask) {
        const MeasurementHold unsafe{bool(mask & 1), bool(mask & 2), bool(mask & 4)};
        AcquisitionTiming timing;
        timing.begin(10, true, unsafe);
        TEST_ASSERT_TRUE(timing.finish(4011, true, unsafe) == TickTiming::Overrun);
        TEST_ASSERT_TRUE(timing.begin(5011, true, unsafe) == TickTiming::Overrun);
        timing.reset();
        timing.begin(10, false, safe);
        TEST_ASSERT_TRUE(timing.finish(4011, false, safe) == TickTiming::Overrun);
        TEST_ASSERT_TRUE(timing.begin(5011, true, safe) == TickTiming::Overrun);
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_guard_duration_and_gap_boundaries);
    RUN_TEST(test_guard_never_extends_unprotected_or_cross_phase_ticks);
    RUN_TEST(test_ten_distinct_exposures_and_single_transaction_slots);
    RUN_TEST(test_color_exposure_edges_reject_stale_or_late_words);
    RUN_TEST(test_color_cancel_restore_or_mark_unready);
    RUN_TEST(test_capture_noise_rollover_and_cutoff);
    RUN_TEST(test_shared_ownership_timeout_cancel_and_clean_recovery);
    RUN_TEST(test_capture_stop_failure_blocks_reuse);
    RUN_TEST(test_pipeline_profile_snapshot_and_repeated_cycles);
    RUN_TEST(test_pipeline_timeout_overrun_rejects_even_successful_words);
    RUN_TEST(test_pipeline_stop_in_each_phase_and_fault_priority);
    RUN_TEST(test_stop_during_wire_does_not_retry_or_publish);
    RUN_TEST(test_slow_echo_drain_is_included_in_tick_grade);
    RUN_TEST(test_pipeline_nack_delay_and_release_inhibit_loss);
    RUN_TEST(test_pre_dispatch_elapsed_blocks_new_wire);
    RUN_TEST(test_observed_late_overrun_blocks_wire_restore);
    return UNITY_END();
}
