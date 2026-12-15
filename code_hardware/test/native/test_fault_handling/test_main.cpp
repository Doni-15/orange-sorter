#include <unity.h>

#include "Behavior.hpp"
#include "Integration.hpp"

void setUp() {}
void tearDown() {}

int main() {
    UNITY_BEGIN();
    RUN_TEST(fault_test::test_config_validation_and_disarmed_boot_defaults);
    RUN_TEST(fault_test::test_all_21_failure_modes_classification_and_isolation);
    RUN_TEST(fault_test::test_exhaustive_15_state_containment_policy_and_wire_contract);
    RUN_TEST(fault_test::test_suspected_jam_all_five_modes_bounded_windows_and_no_auto_cycling);
    RUN_TEST(fault_test::test_uint32_timer_rollover_across_dwell_and_jam_windows);
    RUN_TEST(fault_test::test_simultaneous_failure_priority_sensor_stop_comm_and_jam);
    RUN_TEST(fault_test::test_exhaustive_1024_recovery_precondition_combinations);
    RUN_TEST(fault_test::test_recovery_remote_v4_bypass_blocked_and_single_shot_consumption);
    RUN_TEST(fault_test::test_reset_and_restart_return_strictly_disarmed_and_clear_stale_state);
    RUN_TEST(fault_test::test_communication_failures_never_halt_local_sorting_or_clear_fault);
    RUN_TEST(fault_test::test_option_a_timing_overrun_detection_and_no_fault_allowance_claim);
    RUN_TEST(fault_test::test_oled_projection_and_option_a_display_guard);
    RUN_TEST(fault_test::test_blynk_safety_gates_and_effective_sorter_permission);
    RUN_TEST(fault_test::test_fault_before_and_after_confirmed_exit_diagnostics);
    RUN_TEST(fault_test::test_randomized_4000_step_safety_oracle_and_transition_pairs);
    RUN_TEST(fault_test::test_integration_fault_injection_every_active_fsm_phase_and_recovery);
    RUN_TEST(fault_test::test_integration_suspected_jam_missing_exit_and_gate_closure_obstruction);
    RUN_TEST(fault_test::test_integration_cooperative_acquisition_cleanup_overrun_and_hold_loss);
    RUN_TEST(fault_test::test_integration_combined_fault_with_full_offline_queue_serial_backpressure_and_reconnect);
    RUN_TEST(fault_test::test_integration_mixed_normal_failure_cycles_and_display_view_ordering_invariant);
    RUN_TEST(fault_test::test_integration_fsm_release_timeout_correlates_to_jam_and_preserves_pending_outcome);
    RUN_TEST(fault_test::test_remediation_c01_autonomous_sorter_fault_and_invalid_state_latch);
    RUN_TEST(fault_test::test_remediation_c02_bad_echo_counts_per_ping_not_per_4ms_tick);
    RUN_TEST(fault_test::test_remediation_c03_gate_held_closing_open_containment_and_i03_wire_guard);
    RUN_TEST(fault_test::test_remediation_c04_outcome_dedup_stale_and_tampered_rejected_fail_closed);
    RUN_TEST(fault_test::test_remediation_c05_recovery_checks_guide_gate_moving_and_active_state);
    RUN_TEST(fault_test::test_remediation_i01_i02_i04_i06_m01_m02_edge_cases);
    RUN_TEST(fault_test::test_remediation_i05_single_shot_rehome_drives_orangesorter_without_override);
    return UNITY_END();
}
