#include <unity.h>

#include <Arduino.h>

#include "application/UltrasonicSampler.hpp"

using namespace orange_sorter;
using namespace orange_sorter::application;
using hardware::SizeSensorError;

namespace {
constexpr PresenceProfile kProfile{{7, models::CalibrationOrigin::Synthetic},
                                   {165.0f, 35.0f, 85.0f, 125.0f}, 155.0f, 175.0f};
constexpr PresencePolicy kPolicy{3, 3, 100, 200};

void test_arrival_and_marked_exit_debounce() {
    FruitPresenceTracker tracker(kProfile, kPolicy);
    TEST_ASSERT_TRUE(tracker.profileValid());
    const auto push = [&](uint32_t id, float value) {
        const uint32_t time = id * 70;
        return tracker.observe({id, time, SizeSensorError::Ok, value}, time);
    };
    TEST_ASSERT_FALSE(push(1, 100).event);
    TEST_ASSERT_FALSE(push(2, 100).event);
    const auto arrival = push(3, 100);
    TEST_ASSERT_TRUE(arrival.event && arrival.event->kind == PresenceEventKind::Arrival);
    TEST_ASSERT_TRUE(tracker.authorizeExit(arrival.event->cycleId, 211));
    TEST_ASSERT_FALSE(push(4, 165).event);
    TEST_ASSERT_FALSE(push(5, 165).event);
    const auto exit = push(6, 165);
    TEST_ASSERT_TRUE(exit.event && exit.event->kind == PresenceEventKind::Exit);
    TEST_ASSERT_EQUAL_UINT32(arrival.event->cycleId, exit.event->cycleId);
    TEST_ASSERT_FALSE(push(7, 165).event);
}

void test_ping_rebases_after_batch_failure() {
    UltrasonicSampler sampler;
    TEST_ASSERT_TRUE(sampler.begin() == SizeSensorError::Ok);
    test_gpio::state.useEchoScript = true;
    test_gpio::state.scriptedEchoes.push_back({0, 200, 600});
    test_clock::advance(60999);
    TEST_ASSERT_FALSE(sampler.tryReadPresence());
    test_clock::advance(1);
    const auto first = sampler.tryReadPresence();
    TEST_ASSERT_TRUE(first && first->status == SizeSensorError::Ok);
    models::SizeReading out{};
    test_gpio::state.scriptedEchoes.push_back({});
    TEST_ASSERT_TRUE(sampler.readSize(kProfile.chamber, out) == SizeSensorError::EchoTimeout);
    test_clock::advance(60999);
    TEST_ASSERT_FALSE(sampler.tryReadPresence());
    test_clock::advance(1);
    test_gpio::state.scriptedEchoes.push_back({0, 200, 600});
    const auto second = sampler.tryReadPresence();
    TEST_ASSERT_TRUE(second && second->status == SizeSensorError::Ok);
}
}

#include "TrackerChecks.hpp"
#include "SequenceChecks.hpp"
#include "SamplerChecks.hpp"

void setUp() {
    test_gpio::state = {};
    test_clock::virtualTime = true;
    test_clock::nowUs = 0;
    test_clock::waitedUs = 0;
    test_clock::extraDelayUs = 0;
}
void tearDown() {}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_arrival_and_marked_exit_debounce);
    RUN_TEST(test_ping_rebases_after_batch_failure);
    RUN_TEST(test_chamber_classification_boundaries_and_fault_values);
    RUN_TEST(test_invalid_profiles_policies_and_composition);
    RUN_TEST(test_startup_noise_and_debounce_count_extremes);
    RUN_TEST(test_fault_at_every_streak_position);
    RUN_TEST(test_marker_contract_and_unexpected_disappearance);
    RUN_TEST(test_release_boundary_and_reset_reject_old_samples);
    RUN_TEST(test_freshness_capture_gaps_and_serial_replay);
    RUN_TEST(test_rollover_jam_timeout_and_recovery);
    RUN_TEST(test_pause_invalidates_old_evidence_even_without_long_gap);
    RUN_TEST(test_exhaustive_short_traces_against_event_oracle);
    RUN_TEST(test_seeded_long_traces_against_event_oracle);
    RUN_TEST(test_raw_due_boundaries_faults_and_no_catch_up);
    RUN_TEST(test_guard_crosses_micros_and_ms_rollovers_with_timeouts);
    RUN_TEST(test_batch_and_raw_share_guard_after_each_return);
    RUN_TEST(test_stage6_handoffs_success_fail_timeout_and_late);
    RUN_TEST(test_fixed_seed_shared_sensor_stress);
    return UNITY_END();
}
