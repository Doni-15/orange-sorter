#include <unity.h>

#include "application/OrangeSorter.hpp"
#include "Behavior.hpp"
#include "Sequences.hpp"
#include "Integration.hpp"

using namespace orange_sorter;

class Unready final : public classification::IClassifier {
public:
    bool isReady() const override { return false; }
    const char* modelVersion() const override { return "UNINITIALIZED"; }
    classification::ClassifierError classify(const models::FruitMeasurement&,
                                               models::ClassificationResult&) const override {
        return classification::ClassifierError::ModelNotReady;
    }
};

void setUp() {}
void tearDown() {}

void simulated_begin_defers_rehome_until_fresh_empty() {
    const application::AcquisitionProfile profile{
        42, models::CalibrationOrigin::Synthetic, {}, {}, {165, 35, 65, 135}};
    application::FruitPresenceTracker tracker{{{42, models::CalibrationOrigin::Synthetic},
        profile.size, 159, 169}, {2, 2, 100, 200}};
    hardware::GateActuator gate;
    hardware::SortingActuator guide;
    Unready classifier;
    application::SorterSensors sensors{
        &sensors, [](void*) { return std::optional<application::PresenceSample>{}; },
        [](void*) { return true; },
        [](void*, const application::AcquisitionProfile&) { return std::optional<uint32_t>{}; },
        [](void*) { return std::optional<application::AcquisitionResult>{}; },
        [](void*) { return false; }, [](void*) { return false; }, [](void*) {}};
    application::OrangeSorter sorter{{sensors, tracker, gate, guide, classifier, profile,
        {1'000, 2'500, 1'000, 3'000, 100, 20, 1'200, 100, 1'900, 100, 300},
        [](void*) { return application::SorterPermission{true, false, false, true, true, true}; }}};
    TEST_ASSERT_TRUE(sorter.begin());
    sorter.tick(0);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(application::SystemState::Uninitialized),
                           static_cast<uint8_t>(sorter.state()));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(hardware::GateState::Detached),
                           static_cast<uint8_t>(gate.state()));
}

void production_timing_completes_all_three_routes_after_fresh_release_authorization() {
    using namespace fsm_test;
    constexpr SortingPolicy policy{1500, 2500, 500, 1000, 200, 250, 1200, 200, 2000, 200, 300};
    const struct { MaturityCategory label; TargetBin bin; } cases[] = {
        {MaturityCategory::Mentah, TargetBin::W1_Mentah},
        {MaturityCategory::SetengahMatang, TargetBin::W2_SetengahMatang},
        {MaturityCategory::Matang, TargetBin::W3_Matang},
    };
    Fixture fixture(0u, kProfile, policy);
    fixture.boot();
    for (const auto& route : cases) {
        fixture.classifier.maturity = route.label;
        fixture.admit();
        const auto outcome = fixture.success();
        TEST_ASSERT_TRUE(outcome.route && outcome.route->targetBin == route.bin);
    }
}

void decision_that_expires_during_final_motion_window_never_dispatches_open() {
    using namespace fsm_test;
    constexpr SortingPolicy policy{1500, 2500, 500, 1000, 200, 250, 1200, 200, 2000, 200, 300};
    for (const bool expire : {false, true}) {
        Fixture fixture(0u, kProfile, policy);
        fixture.classifier.maturity = MaturityCategory::Matang;
        fixture.boot();
        fixture.admit();
        fixture.until(SystemState::GuideSettling, false);
        fixture.permission.gatePathClear = false;
        const uint32_t publishedAt = fixture.acquisitionStartMs + fixture.readyAfterMs;
        while (millis() - publishedAt < 998u) {
            fixture.step(1000u);
        }
        TEST_ASSERT_EQUAL_UINT32(998u, millis() - publishedAt);
        TEST_ASSERT_TRUE(fixture.sorter.state() == SystemState::GuideSettling);
        fixture.permission.gatePathClear = true;
        if (expire) {
            fixture.onPermissionRead = [](Fixture* f) {
                if (f->tracker.view(millis()).state == PresenceState::AwaitingExit &&
                    millis() - (f->acquisitionStartMs + f->readyAfterMs) == 999u) {
                    test_clock::advance(1000u);
                }
            };
        }
        fixture.step(1000u);
        if (expire) {
            TEST_ASSERT_EQUAL_UINT32(1000u, millis() - publishedAt);
            TEST_ASSERT_TRUE(fixture.gate.state() == hardware::GateState::Closed);
            const auto outcome = fixture.sorter.takeOutcome();
            TEST_ASSERT_TRUE(outcome && outcome->reason == CycleReason::Interlock && !outcome->openAccepted);
        } else {
            TEST_ASSERT_EQUAL_UINT32(999u, millis() - publishedAt);
            TEST_ASSERT_TRUE(fixture.sorter.state() == SystemState::ReleasingFruit);
        }
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(simulated_begin_defers_rehome_until_fresh_empty);
    RUN_TEST(production_timing_completes_all_three_routes_after_fresh_release_authorization);
    RUN_TEST(decision_that_expires_during_final_motion_window_never_dispatches_open);
    using namespace fsm_test;
    RUN_TEST(all_business_routes_preserve_the_milestone_order);
    RUN_TEST(passively_disarmed_and_profile_authorization_are_separate);
    RUN_TEST(occupied_startup_and_unavailable_classifier_never_attach);
    RUN_TEST(rejected_classification_and_slow_failures_never_open);
    RUN_TEST(retired_attempt_tokens_and_untrusted_metadata_fail_closed);
    RUN_TEST(wait_for_fresh_fruit_and_real_guide_route_before_release);
    RUN_TEST(missed_exit_and_exclusive_deadline_never_force_close);
    RUN_TEST(exit_does_not_authorize_standby_without_clearance);
    RUN_TEST(stop_holds_pwm_and_rehome_is_explicit);
    RUN_TEST(missed_cleanup_window_quarantines_attempt);
    RUN_TEST(completion_slot_is_immutable_and_backpressures_admission);
    RUN_TEST(clocks_and_identity_wrap_without_accepting_old_data);
    RUN_TEST(no_close_without_separate_gate_clearance);
    RUN_TEST(acquisition_expiry_and_slow_ok_result_never_advance);
    RUN_TEST(synchronous_return_at_old_deadline_is_not_completion);
    RUN_TEST(permission_revoked_during_readiness_blocks_motion);
    RUN_TEST(fruit_detected_interlock_and_drain_failures_fault_instead_of_hold);
    RUN_TEST(interrupted_active_rehome_faults_instead_of_holding_open_gate);
    RUN_TEST(slow_or_faulted_readiness_check_never_masked_by_classification_reject);
    RUN_TEST(stale_tick_argument_does_not_corrupt_fault_drain_or_uptime);
    RUN_TEST(open_gate_recovery_resets_gate_closing_deadline);
    RUN_TEST(fault_drain_abandons_immediately_without_validated_wire_hold);
    RUN_TEST(guide_command_angle_preserved_on_deadline_fault_during_positioning);
    RUN_TEST(additive_closed_allowance_and_late_exit_gate_clearance_boundaries);
    RUN_TEST(pending_outcome_blocks_begin_recovery_until_consumed);
    RUN_TEST(release_open_failure_closing_fault_and_standby_fault_contain_safely);
    RUN_TEST(minor_fail_fast_gate_halt_priority_and_measuring_guide_standby_checks);
    RUN_TEST(unexpected_empty_with_lost_route_faults_instead_of_hold);
    RUN_TEST(route_lost_faulted_actuator_during_recovery_never_enters_hold);
    RUN_TEST(measuring_overrun_and_fault_drain_overrun_immediately_abandon);
#if !defined(ORANGE_SORTER_MUTATION_QUICK)
    RUN_TEST(scheduler_sequences_with_seed_and_bounded_enum);
    RUN_TEST(timed_state_seeded_sequences_reach_all_cycle_phases);
    RUN_TEST(faults_cut_every_live_state_and_stress_runtime_cycles);
#endif
    RUN_TEST(integrated_real_acquisition_tracker_rule_and_stage4_drivers);
    RUN_TEST(integrated_fault_drain_and_abandon_with_real_cooperative_acquisition);
#if !defined(ORANGE_SORTER_MUTATION_QUICK)
    print_transition_coverage();
#endif
    return UNITY_END();
}
