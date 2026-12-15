#include <unity.h>

#include "Behavior.hpp"
#include "Integration.hpp"

void setUp() {}
void tearDown() {}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(cloud_client_test::test_config_validation_ssot_defaults_placeholders_and_owned_credential_buffers);
    RUN_TEST(cloud_client_test::test_v0_to_v14_independent_mapping_oracle_all_9_combinations_and_absent_invalid_fields);
    RUN_TEST(cloud_client_test::test_connection_lifecycle_wifi_dependency_auth_fail_timeout_backoff_and_teardown);
    RUN_TEST(cloud_client_test::test_rate_limiting_mid_batch_disconnect_partial_write_retry_and_delivery_honesty);
    RUN_TEST(cloud_client_test::test_pending_event_anti_overwrite_duplicate_rejection_and_stage15_handover);
    RUN_TEST(cloud_client_test::test_remote_v4_auto_mode_safety_all_local_gates_retained_and_stale_commands);
    RUN_TEST(cloud_client_test::test_monotonic_rollover_clock_regression_timing_overrun_and_allow_io_gating);
    RUN_TEST(cloud_client_test::test_exhaustive_small_domain_blynk_connection_and_v4_safety_matrices);
    RUN_TEST(cloud_client_test::test_fixed_seed_2000_step_randomized_fault_injection_against_reference_oracle);
    RUN_TEST(cloud_client_test::test_integration_full_stage10b_to_14_pipeline_online_offline_reconnect_and_v4_safety);
    RUN_TEST(cloud_client_test::test_integration_phase0_compatibility_and_offline_burst_stage15_handover);
    RUN_TEST(cloud_client_test::test_remediation_c01_live_status_and_counters_never_clobbered_by_stale_batches);
    RUN_TEST(cloud_client_test::test_remediation_c02_reconnect_new_session_accepts_v4_emergency_stop_seq_1);
    RUN_TEST(cloud_client_test::test_remediation_i03_reset_session_clears_stale_counters_and_resyncs_zero);
    RUN_TEST(cloud_client_test::test_remediation_i04_bounded_timestamp_validation_and_observe_pipeline_guard);
    RUN_TEST(cloud_client_test::test_remediation_m02_m03_m05_strict_no_io_same_tick_cmd_guard_and_backoff_clear);
    RUN_TEST(cloud_client_test::test_remediation_i02_stage15_handover_replay_and_duplicate_protection);
    RUN_TEST(cloud_client_test::test_remediation_m01_m04_branch_coverage_aborts_rejected_holdover_and_cmd_wraparound);
    return UNITY_END();
}
