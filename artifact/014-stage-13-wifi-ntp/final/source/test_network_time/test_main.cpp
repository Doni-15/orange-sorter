#include <unity.h>

#include "Behavior.hpp"
#include "Integration.hpp"

void setUp() {}
void tearDown() {}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(network_time_test::test_config_validation_rejects_missing_placeholders_invalid_ranges_and_accepts_open_network);
    RUN_TEST(network_time_test::test_calendar_formatting_utc_and_wib_against_posix_oracle);
    RUN_TEST(network_time_test::test_wifi_initial_connect_ip_requirement_timeout_and_bounded_backoff);
    RUN_TEST(network_time_test::test_ntp_unavailable_invalid_epoch_valid_sync_resync_and_clock_corrections);
    RUN_TEST(network_time_test::test_disconnect_holdover_sync_stale_uptime_fallback_and_anti_backfill);
    RUN_TEST(network_time_test::test_monotonic_uint32_rollover_preserves_backoff_timeouts_and_wall_clock);
    RUN_TEST(network_time_test::test_timing_overrun_detection_and_allow_network_io_gating);
    RUN_TEST(network_time_test::test_fixed_seed_2000_step_randomized_fault_injection_against_reference_oracle);
    RUN_TEST(network_time_test::test_exhaustive_small_domain_wifi_and_ntp_transition_matrices);
    RUN_TEST(network_time_test::test_integration_offline_sync_disconnect_reconnect_with_real_sorter_and_pipeline);
    RUN_TEST(network_time_test::test_integration_network_timing_overrun_preserves_pipeline_and_counters);
    RUN_TEST(network_time_test::test_remediation_c01_owned_config_strings_and_null_normalization);
    RUN_TEST(network_time_test::test_remediation_i01_i02_live_sync_status_and_holdover_when_stale_or_unreachable);
    RUN_TEST(network_time_test::test_remediation_i03_request_disconnect_holds_disconnected_across_ticks);
    RUN_TEST(network_time_test::test_remediation_i04_transport_teardown_on_missing_ip_ntp_success_and_reset);
    RUN_TEST(network_time_test::test_remediation_i05_i06_reordered_ntp_seq_and_stale_connected_poll_skip_ntp);
    RUN_TEST(network_time_test::test_remediation_i07_clock_regression_does_not_underflow_timeout_or_backoff);
    RUN_TEST(network_time_test::test_remediation_m01_m02_m03_ntp_failure_reset_timezone_and_hostname_whitespace);
    RUN_TEST(network_time_test::test_branch_coverage_defaults_dst_mid_tick_budget_multi_ntp_backoff_and_timestamp_edges);
    return UNITY_END();
}
