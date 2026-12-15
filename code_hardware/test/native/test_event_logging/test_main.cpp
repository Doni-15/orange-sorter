#include <unity.h>

#include "Behavior.hpp"
#include "Integration.hpp"

void setUp() {}
void tearDown() {}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(event_log_test::test_csv_header_exact_and_boundaries);
    RUN_TEST(event_log_test::test_all_nine_valid_combinations_against_golden_oracle_and_csv_roundtrip);
    RUN_TEST(event_log_test::test_rejected_and_fault_outcomes_preserve_honest_missing_semantics);
    RUN_TEST(event_log_test::test_rejects_missing_partial_invalid_enums_and_corrupted_metadata);
    RUN_TEST(event_log_test::test_validate_rejects_stale_and_tampered_records_and_clears_reused_buffer);
    RUN_TEST(event_log_test::test_numeric_extremes_nan_infinity_negative_zero_and_rollover);
    RUN_TEST(event_log_test::test_csv_escaping_and_exact_buffer_boundaries);
    RUN_TEST(event_log_test::test_all_cycle_reasons_and_calibration_origins_format_deterministically);
    RUN_TEST(event_log_test::test_single_byte_partial_write_streams_exact_payload);
    RUN_TEST(event_log_test::test_sink_bounded_partial_writes_errors_backpressure_duplicates_and_reset);
    RUN_TEST(event_log_test::test_integration_backpressure_partial_writes_and_header_first_with_real_sorter);
    RUN_TEST(event_log_test::test_integration_multi_fruit_bins_rejected_fault_and_non_interference);
    RUN_TEST(event_log_test::test_integration_cycle_id_rollover_with_real_sorter);
    RUN_TEST(event_log_test::test_integration_idle_poll_and_invalid_config_preserves_outcome);
    RUN_TEST(event_log_test::test_integration_two_cycle_pending_backpressure_sink_error_and_eventline_header_suppression);
    return UNITY_END();
}
