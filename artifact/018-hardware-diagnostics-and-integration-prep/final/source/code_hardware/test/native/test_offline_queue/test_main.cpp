#include <unity.h>

#include "Behavior.hpp"
#include "Integration.hpp"

void setUp() {}
void tearDown() {}

int main() {
    UNITY_BEGIN();
    RUN_TEST(offline_queue_test::test_config_validation_ssot_capacity_64_and_resource_bounds);
    RUN_TEST(offline_queue_test::test_empty_single_capacity_minus1_exact_plus1_and_repeated_overflow);
    RUN_TEST(offline_queue_test::test_ring_head_tail_wraparound_and_fifo_order_preservation);
    RUN_TEST(offline_queue_test::test_cycle_id_rollover_uint32_max_to_1_across_queue_and_cloud_client);
    RUN_TEST(offline_queue_test::test_invalid_stale_duplicate_and_out_of_order_record_rejection);
    RUN_TEST(offline_queue_test::test_timestamp_preservation_no_backfill_and_latest_state_not_clobbered_by_replay);
    RUN_TEST(offline_queue_test::test_disconnect_mid_replay_partial_transmission_reconnect_storm_and_rate_limit);
    RUN_TEST(offline_queue_test::test_failed_handover_external_cloud_reset_ambiguous_submission_and_no_silent_drop);
    RUN_TEST(offline_queue_test::test_new_live_event_during_backlog_replay_follows_fifo_and_updates_latest_counters);
    RUN_TEST(offline_queue_test::test_remote_v4_stop_during_backlog_replay_without_starvation);
    RUN_TEST(offline_queue_test::test_reset_session_power_loss_semantics_adopt_and_timing_overrun);
    RUN_TEST(offline_queue_test::test_long_offline_sequence_exceeding_capacity_64_and_full_replay_conservation);
    RUN_TEST(offline_queue_test::test_exhaustive_small_capacity_sequences_against_independent_fifo_oracle);
    RUN_TEST(offline_queue_test::test_fixed_seed_4000_step_randomized_fault_injection_against_fifo_oracle);
    RUN_TEST(offline_queue_test::test_integration_stage10b_to_15_at05_offline_sorting_logging_backpressure_and_fifo_reconnect);
    RUN_TEST(offline_queue_test::test_integration_stage10b_to_15_queue_full_never_blocks_local_sorting_and_v4_stop_during_replay);
    RUN_TEST(offline_queue_test::test_remediation_c01_adopt_and_reset_session_never_clobber_blynk_with_stale_cloud_counters);
    RUN_TEST(offline_queue_test::test_remediation_c02_continuous_active_sorting_substates_never_livelock_status_sync_or_starve_replay);
    RUN_TEST(offline_queue_test::test_remediation_i01_external_cloud_reset_session_reinit_and_offline_inflight_counter_sync);
    RUN_TEST(offline_queue_test::test_remediation_i02_m01_observe_pipeline_invalid_record_no_repeated_double_count_and_error_preserved);
    RUN_TEST(offline_queue_test::test_remediation_i03_status_sync_fifth_pin_and_failure_never_false_flag_ambiguous_submission);
    RUN_TEST(offline_queue_test::test_remediation_i04_i05_adopt_guards_dedup_at_handover_cloud_busy_and_validate_api);
    return UNITY_END();
}
