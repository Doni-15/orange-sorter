#include <unity.h>

#include "Behavior.hpp"
#include "Integration.hpp"

void setUp() {}
void tearDown() {}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(counter_test::test_exhaustive_nine_combinations_across_all_dispositions_against_oracle);
    RUN_TEST(counter_test::test_fault_before_exit_timeout_invalid_echo_and_mismatched_angle_never_count_category);
    RUN_TEST(counter_test::test_duplicate_stale_out_of_order_invalid_and_sequence_rollover);
    RUN_TEST(counter_test::test_counter_overflow_saturates_without_wraparound_for_all_four_buckets);
    RUN_TEST(counter_test::test_snapshot_immutability_repeated_reads_and_reset_restart_semantics);
    RUN_TEST(counter_test::test_pipeline_backpressure_partial_writes_retries_and_no_double_counting);
    RUN_TEST(counter_test::test_fixed_seed_randomized_2500_step_sequence_against_reference_oracle);
    RUN_TEST(counter_test::test_oled_sync_option_a_phase_guard_snapshot_consistency_and_display_failures);
    RUN_TEST(counter_test::test_rejects_impossible_rejected_with_gate_or_exit_flags);
    RUN_TEST(counter_test::test_integration_single_consumer_backpressure_and_oled_sync_with_real_sorter);
    RUN_TEST(counter_test::test_integration_18_mixed_consecutive_fruits_including_fault_after_exit_and_rejected);
    RUN_TEST(counter_test::test_integration_sequence_rollover_and_session_restart_with_real_sorter);
    RUN_TEST(counter_test::test_integration_option_a_fault_drain_defers_oled_until_sensor_bus_idle);
    RUN_TEST(counter_test::test_integration_poll_edge_cases_1byte_eventline_overflow_duplicate_and_guards);
    return UNITY_END();
}
