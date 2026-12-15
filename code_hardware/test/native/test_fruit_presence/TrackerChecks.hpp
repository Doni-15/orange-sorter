#pragma once

#include <cmath>
#include <limits>

namespace {
using State = PresenceState;
using Echo = PresenceEcho;
using Kind = PresenceEventKind;
using Origin = models::CalibrationOrigin;

struct Trace {
    FruitPresenceTracker tracker;
    uint32_t now;
    uint32_t id;

    explicit Trace(uint32_t time = 0, uint32_t previousId = 0, uint32_t firstCycle = 1,
                   PresencePolicy policy = kPolicy)
        : tracker(kProfile, policy, firstCycle), now(time), id(previousId) {}

    PresenceUpdate push(float distanceMm, SizeSensorError status = SizeSensorError::Ok,
                        uint32_t gapMs = 70) {
        now += gapMs;
        if (++id == 0) {
            id = 1;
        }
        return tracker.observe({id, now, status, distanceMm}, now);
    }

    uint32_t arrive() {
        TEST_ASSERT_FALSE(push(100).event);
        TEST_ASSERT_FALSE(push(100).event);
        const auto result = push(100);
        TEST_ASSERT_TRUE(result.event && result.event->kind == Kind::Arrival);
        TEST_ASSERT_TRUE(result.view.liveEvidence);
        return result.event->cycleId;
    }
};

void assertEcho(const PresenceUpdate& result, Echo expected) {
    TEST_ASSERT_TRUE(result.view.lastEcho == expected);
    TEST_ASSERT_FALSE(result.event);
}

void test_chamber_classification_boundaries_and_fault_values() {
    const auto limit = std::numeric_limits<float>::infinity();
    const struct { float value; Echo below, exact, above; } rows[] = {
        {20, Echo::Invalid, Echo::Ambiguous, Echo::Ambiguous},
        {85, Echo::Ambiguous, Echo::FruitRange, Echo::FruitRange},
        {125, Echo::FruitRange, Echo::FruitRange, Echo::Ambiguous},
        {155, Echo::Ambiguous, Echo::EmptyRange, Echo::EmptyRange},
        {175, Echo::EmptyRange, Echo::EmptyRange, Echo::Ambiguous},
        {4000, Echo::Ambiguous, Echo::Ambiguous, Echo::Invalid},
    };
    for (const auto& row : rows) {
        Trace trace;
        assertEcho(trace.push(std::nextafter(row.value, -limit)), row.below);
        assertEcho(trace.push(row.value), row.exact);
        // A one-sample tracker isolates endpoint classification from debounce.
        Trace next;
        assertEcho(next.push(std::nextafter(row.value, limit)), row.above);
    }

    Trace trace;
    for (float value : {limit, -limit, std::numeric_limits<float>::quiet_NaN(),
                        0.0f, -0.0f, -50.0f, std::numeric_limits<float>::max()}) {
        assertEcho(trace.push(value), Echo::Invalid);
    }
    for (SizeSensorError error : {SizeSensorError::EchoTimeout, SizeSensorError::BelowDeadZone,
                                   SizeSensorError::OutOfRange, SizeSensorError::NotInitialized,
                                   static_cast<SizeSensorError>(255)}) {
        for (float value : {100.0f, 165.0f}) {
            assertEcho(trace.push(value, error), error == SizeSensorError::EchoTimeout
                           ? Echo::Timeout : Echo::Invalid);
        }
    }
}

void test_invalid_profiles_policies_and_composition() {
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    const auto inf = std::numeric_limits<float>::infinity();
    const PresenceProfile inputs[] = {
        {{0, Origin::Synthetic}, kProfile.chamber, 155, 175},
        {{7, Origin::Physical}, kProfile.chamber, 155, 175},
        {{7, Origin::Provisional}, kProfile.chamber, 155, 175},
        {{7, Origin::Unspecified}, kProfile.chamber, 155, 175},
        {{7, static_cast<Origin>(255)}, kProfile.chamber, 155, 175},
        {kProfile.provenance, {nan, 35, 85, 125}, 155, 175},
        {kProfile.provenance, {165, 90, 85, 125}, 155, 175},
        {kProfile.provenance, {165, 35, 125, 85}, 155, 175},
        {kProfile.provenance, kProfile.chamber, 125, 175},
        {kProfile.provenance, kProfile.chamber, 110, 175},
        {kProfile.provenance, kProfile.chamber, 175, 155},
        {kProfile.provenance, kProfile.chamber, 155, 155},
        {kProfile.provenance, kProfile.chamber, nan, 175},
        {kProfile.provenance, kProfile.chamber, 155, inf},
        {kProfile.provenance, kProfile.chamber, 155, 4001}
    };
    const auto reject = [](PresenceProfile profile, PresencePolicy policy) {
        FruitPresenceTracker tracker(profile, policy);
        TEST_ASSERT_FALSE(tracker.profileValid());
        TEST_ASSERT_FALSE(tracker.matchesProfile(profile.provenance, profile.chamber));
        for (uint32_t id = 1; id <= 5; ++id) {
            const auto result = tracker.observe({id, id * 70, SizeSensorError::Ok, 100}, id * 70);
            TEST_ASSERT_TRUE(result.view.state == State::Unknown);
            assertEcho(result, Echo::Invalid);
            TEST_ASSERT_FALSE(tracker.authorizeExit(1, id * 70));
        }
    };
    for (const auto& input : inputs) {
        reject(input, kPolicy);
    }
    for (const auto& policy : {PresencePolicy{0, 3, 100, 200}, PresencePolicy{3, 0, 100, 200},
                               PresencePolicy{3, 3, 0, 200}, PresencePolicy{3, 3, 100, 0},
                               PresencePolicy{3, 3, 0x80000000u, 200},
                               PresencePolicy{3, 3, 100, 0x80000000u},
                               PresencePolicy{3, 3, 100, 60}}) {
        reject(kProfile, policy);
    }
    FruitPresenceTracker tracker(kProfile, {1, 1, 1, 61});
    TEST_ASSERT_TRUE(tracker.matchesProfile(kProfile.provenance, kProfile.chamber));
    TEST_ASSERT_FALSE(tracker.matchesProfile({8, Origin::Synthetic}, kProfile.chamber));
    TEST_ASSERT_FALSE(tracker.matchesProfile({7, Origin::Physical}, kProfile.chamber));
    TEST_ASSERT_FALSE(tracker.matchesProfile(kProfile.provenance, {166, 35, 85, 125}));
    TEST_ASSERT_FALSE(tracker.matchesProfile(kProfile.provenance, {165, 36, 85, 125}));
    TEST_ASSERT_FALSE(tracker.matchesProfile(kProfile.provenance, {165, 35, 84, 125}));
    TEST_ASSERT_FALSE(tracker.matchesProfile(kProfile.provenance, {165, 35, 85, 126}));
}

void test_startup_noise_and_debounce_count_extremes() {
    Trace trace;
    for (auto d : {165.0f, 150.0f, 164.0f, 165.0f}) {
        const auto result = trace.push(d);
        TEST_ASSERT_TRUE(result.view.state == State::Unknown);
        TEST_ASSERT_FALSE(result.event);
    }
    for (unsigned i = 0; i < 20; ++i) {
        const auto result = trace.push(166);
        TEST_ASSERT_TRUE(result.view.state == State::Empty && result.view.liveEvidence);
        TEST_ASSERT_FALSE(result.event);
    }
    // Chatter at the two sides of the ambiguous gap without consecutive evidence.
    for (unsigned i = 0; i < 4; ++i) {
        for (auto d : {125.0f, 125.01f, 155.0f, 154.99f}) {
            TEST_ASSERT_FALSE(trace.push(d).event);
        }
    }
    const auto id = trace.arrive();
    for (auto d : {125.01f, 84.99f, 100.0f, 165.0f}) {
        TEST_ASSERT_FALSE(trace.push(d).event);
    }
    TEST_ASSERT_FALSE(trace.tracker.authorizeExit(id, trace.now));
    for (unsigned i = 0; i < 30; ++i) {
        TEST_ASSERT_FALSE(trace.push(99).event);
    }
    TEST_ASSERT_TRUE(trace.tracker.authorizeExit(id, trace.now));
    TEST_ASSERT_FALSE(trace.push(165).event);
    TEST_ASSERT_FALSE(trace.push(124).event);
    TEST_ASSERT_FALSE(trace.push(165).event);
    TEST_ASSERT_FALSE(trace.push(165).event);
    TEST_ASSERT_TRUE(trace.push(165).event.has_value());

    for (const auto count : {1u, 255u}) {
        Trace boundary(0, 0, 1, {static_cast<uint8_t>(count), static_cast<uint8_t>(count), 100, 200});
        for (unsigned i = 1; i <= count + 8; ++i) {
            TEST_ASSERT_EQUAL(i == count, boundary.push(100).event.has_value());
        }
        TEST_ASSERT_TRUE(boundary.tracker.authorizeExit(1, boundary.now));
        for (unsigned i = 1; i <= count + 8; ++i) {
            TEST_ASSERT_EQUAL(i == count, boundary.push(165).event.has_value());
        }
    }
}

void test_fault_at_every_streak_position() {
    for (bool exit : {false, true}) {
        for (unsigned position = 0; position < 3; ++position) {
            for (Echo fault : {Echo::Invalid, Echo::Timeout, Echo::Ambiguous, Echo::Stale}) {
                Trace trace;
                const float target = exit ? 165 : 100;
                if (exit) {
                    const auto cycle = trace.arrive();
                    TEST_ASSERT_TRUE(trace.tracker.authorizeExit(cycle, trace.now));
                }
                for (unsigned i = 0; i < position; ++i) {
                    TEST_ASSERT_FALSE(trace.push(target).event);
                }
                PresenceUpdate faultResult;
                switch (fault) {
                    case Echo::Invalid:
                        faultResult = trace.push(target, SizeSensorError::OutOfRange);
                        break;
                    case Echo::Timeout:
                        faultResult = trace.push(target, SizeSensorError::EchoTimeout);
                        break;
                    case Echo::Ambiguous:
                        faultResult = trace.push(140);
                        break;
                    default:
                        faultResult = trace.tracker.observe({trace.id, trace.now, SizeSensorError::Ok, target},
                                                            trace.now);
                        break;
                }
                assertEcho(faultResult, fault);
                TEST_ASSERT_FALSE(faultResult.view.liveEvidence);
                TEST_ASSERT_FALSE(trace.push(target).event);
                TEST_ASSERT_FALSE(trace.push(target).event);
                const auto confirmed = trace.push(target);
                TEST_ASSERT_TRUE(confirmed.event && confirmed.event->kind == (exit ? Kind::Exit : Kind::Arrival));
            }
        }
    }
}

void test_marker_contract_and_unexpected_disappearance() {
    Trace trace;
    TEST_ASSERT_FALSE(trace.tracker.authorizeExit(1, trace.now));
    for (unsigned i = 0; i < 4; ++i) {
        TEST_ASSERT_FALSE(trace.push(165).event);
    }
    TEST_ASSERT_FALSE(trace.tracker.authorizeExit(1, trace.now));
    auto id = trace.arrive();
    TEST_ASSERT_FALSE(trace.tracker.authorizeExit(id + 1, trace.now));
    TEST_ASSERT_FALSE(trace.tracker.authorizeExit(id, trace.now + 101));
    for (unsigned i = 0; i < 4; ++i) {
        const auto result = trace.push(165);
        TEST_ASSERT_FALSE(result.event);
        TEST_ASSERT_TRUE(result.view.state == State::Occupied);
        TEST_ASSERT_EQUAL(i >= 2, result.view.unexpectedEmpty);
        TEST_ASSERT_FALSE(trace.tracker.authorizeExit(id, trace.now));
    }
    TEST_ASSERT_FALSE(trace.push(100).event);
    TEST_ASSERT_FALSE(trace.push(100).event);
    TEST_ASSERT_FALSE(trace.tracker.authorizeExit(id, trace.now));
    TEST_ASSERT_FALSE(trace.push(100).event);
    TEST_ASSERT_TRUE(trace.tracker.authorizeExit(id, trace.now));
    TEST_ASSERT_FALSE(trace.push(165).event);
    TEST_ASSERT_FALSE(trace.tracker.authorizeExit(id, trace.now));
    TEST_ASSERT_FALSE(trace.push(165).event);
    const auto exit = trace.push(165);
    TEST_ASSERT_TRUE(exit.event && exit.event->kind == Kind::Exit);
    TEST_ASSERT_EQUAL_UINT32(id, exit.event->cycleId);
    TEST_ASSERT_EQUAL_UINT32(trace.id, exit.event->pingId);
    TEST_ASSERT_EQUAL_UINT32(trace.now, exit.event->capturedAtMs);
    TEST_ASSERT_EQUAL_UINT32(7, exit.event->provenance.profileId);
    TEST_ASSERT_TRUE(exit.event->provenance.origin == Origin::Synthetic);
    assertEcho(trace.tracker.observe({trace.id, trace.now, SizeSensorError::Ok, 165}, trace.now), Echo::Stale);
    TEST_ASSERT_TRUE(trace.tracker.view(trace.now).state == State::Empty);
    TEST_ASSERT_FALSE(trace.push(165).event);
    const auto next = trace.arrive();
    TEST_ASSERT_NOT_EQUAL(id, next);
    TEST_ASSERT_FALSE(trace.tracker.authorizeExit(id, trace.now));
}

void test_release_boundary_and_reset_reject_old_samples() {
    for (const uint32_t capture : {399u, 400u, 401u}) {
        Trace trace;
        const auto cycle = trace.arrive();
        // Refresh occupied without using any pre-marker empty evidence.
        TEST_ASSERT_FALSE(trace.push(100, SizeSensorError::Ok, 128).event);
        TEST_ASSERT_TRUE(trace.tracker.authorizeExit(cycle, 400));
        const auto first = trace.tracker.observe({++trace.id, capture, SizeSensorError::Ok, 165}, 401);
        // Latest capture 338 makes all three candidates satisfy the minimum gap.
        assertEcho(first, capture <= 400 ? Echo::Stale : Echo::EmptyRange);
        trace.now = 401;
        TEST_ASSERT_FALSE(trace.push(165).event);
        const auto next = trace.push(165);
        TEST_ASSERT_EQUAL(capture == 401, next.event.has_value());
        if (capture <= 400) {
            TEST_ASSERT_TRUE(trace.push(165).event.has_value());
        }
    }
    for (bool armed : {false, true}) {
        Trace trace;
        const auto id = trace.arrive();
        if (armed) {
            TEST_ASSERT_TRUE(trace.tracker.authorizeExit(id, trace.now));
            TEST_ASSERT_FALSE(trace.push(165).event);
            TEST_ASSERT_FALSE(trace.push(165).event);
        }
        trace.now += 70;
        trace.tracker.reset(trace.now);
        TEST_ASSERT_TRUE(trace.tracker.view(trace.now).state == State::Unknown);
        TEST_ASSERT_FALSE(trace.tracker.view(trace.now).liveEvidence);
        TEST_ASSERT_FALSE(trace.tracker.view(trace.now).lastEcho);
        assertEcho(trace.tracker.observe({++trace.id, trace.now, SizeSensorError::Ok, 165}, trace.now),
                   Echo::Stale);
        TEST_ASSERT_FALSE(trace.tracker.authorizeExit(id, trace.now));
        const auto next = trace.arrive();
        TEST_ASSERT_NOT_EQUAL(id, next);
        TEST_ASSERT_FALSE(trace.tracker.authorizeExit(id, trace.now));
    }
}

void test_freshness_capture_gaps_and_serial_replay() {
    for (const uint32_t age : {99u, 100u, 101u, UINT32_MAX, 0x80000000u}) {
        Trace trace;
        const auto result = trace.tracker.observe({1, 700, SizeSensorError::Ok, 100}, 700 + age);
        assertEcho(result, age <= 100 ? Echo::FruitRange : Echo::Stale);
    }
    for (const uint32_t gap : {60u, 61u, 62u, 199u, 200u, 201u}) {
        Trace trace;
        TEST_ASSERT_FALSE(trace.push(100).event);
        TEST_ASSERT_FALSE(trace.push(100).event);
        const auto atBoundary = trace.push(100, SizeSensorError::Ok, gap);
        TEST_ASSERT_EQUAL(gap >= 61 && gap <= 200, atBoundary.event.has_value());
        TEST_ASSERT_TRUE(atBoundary.view.lastEcho == (gap >= 61 ? Echo::FruitRange : Echo::Stale));
    }
    Trace trace;
    TEST_ASSERT_FALSE(trace.push(100).event);
    assertEcho(trace.tracker.observe({2, trace.now, SizeSensorError::Ok, 100}, trace.now), Echo::Stale);
    assertEcho(trace.tracker.observe({0, 140, SizeSensorError::Ok, 100}, 140), Echo::Stale);
    assertEcho(trace.tracker.observe({2, 140, SizeSensorError::Ok, 100}, 140), Echo::Stale);
    assertEcho(trace.tracker.observe({1, 140, SizeSensorError::Ok, 100}, 140), Echo::Stale);
    assertEcho(trace.tracker.observe({0x80000002u, 140, SizeSensorError::Ok, 100}, 140), Echo::Stale);
    // Skip an ID mid-streak and rebuild only from the new sequence.
    trace.id = 2;
    TEST_ASSERT_FALSE(trace.push(100).event);
    TEST_ASSERT_FALSE(trace.push(100).event);
    ++trace.id;
    TEST_ASSERT_FALSE(trace.push(100).event);
    TEST_ASSERT_FALSE(trace.push(100).event);
    TEST_ASSERT_TRUE(trace.push(100).event.has_value());
    TEST_ASSERT_TRUE(trace.tracker.view(trace.now + 100).liveEvidence);
    TEST_ASSERT_FALSE(trace.tracker.view(trace.now + 101).liveEvidence);
}

void test_rollover_jam_timeout_and_recovery() {
    Trace trace(UINT32_MAX - 210, UINT32_MAX - 2, UINT32_MAX);
    const auto cycle = trace.arrive();
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, cycle);
    TEST_ASSERT_EQUAL_UINT32(1, trace.id);
    TEST_ASSERT_TRUE(trace.tracker.view(20).liveEvidence);
    TEST_ASSERT_TRUE(trace.tracker.authorizeExit(cycle, 20));
    assertEcho(trace.tracker.observe({UINT32_MAX, trace.now, SizeSensorError::Ok, 165}, 20), Echo::Stale);
    for (unsigned i = 0; i < 20; ++i) {
        TEST_ASSERT_FALSE(trace.push(100).event);
        TEST_ASSERT_TRUE(trace.tracker.view(trace.now).state == State::AwaitingExit);
    }
    assertEcho(trace.push(165, SizeSensorError::EchoTimeout), Echo::Timeout);
    assertEcho(trace.push(165, SizeSensorError::NotInitialized), Echo::Invalid);
    TEST_ASSERT_TRUE(trace.tracker.view(trace.now + 1000).state == State::AwaitingExit);
    TEST_ASSERT_FALSE(trace.push(165, SizeSensorError::Ok, 1000).event);
    TEST_ASSERT_FALSE(trace.push(165).event);
    TEST_ASSERT_TRUE(trace.push(165).event.has_value());
    TEST_ASSERT_EQUAL_UINT32(1, trace.arrive());

    Trace cutoff(UINT32_MAX - 200, 0);
    cutoff.tracker.reset(UINT32_MAX - 40);
    assertEcho(cutoff.tracker.observe({1, UINT32_MAX - 40, SizeSensorError::Ok, 165}, 9), Echo::Stale);
    assertEcho(cutoff.tracker.observe({2, 9, SizeSensorError::Ok, 165}, 9), Echo::EmptyRange);
}

void test_pause_invalidates_old_evidence_even_without_long_gap() {
    Trace trace;
    auto id = trace.arrive();
    trace.tracker.invalidateEvidence(trace.now + 1);
    TEST_ASSERT_FALSE(trace.tracker.authorizeExit(id, trace.now + 1));
    TEST_ASSERT_FALSE(trace.push(100).event);
    TEST_ASSERT_FALSE(trace.push(100).event);
    TEST_ASSERT_FALSE(trace.tracker.authorizeExit(id, trace.now));
    TEST_ASSERT_FALSE(trace.push(100).event);
    TEST_ASSERT_TRUE(trace.tracker.authorizeExit(id, trace.now));
    TEST_ASSERT_FALSE(trace.push(165).event);
    TEST_ASSERT_FALSE(trace.push(165).event);
    trace.tracker.invalidateEvidence(trace.now + 1);
    assertEcho(trace.tracker.observe({++trace.id, trace.now, SizeSensorError::Ok, 165}, trace.now + 1),
               Echo::Stale);
    TEST_ASSERT_FALSE(trace.push(165).event);
    TEST_ASSERT_FALSE(trace.push(165).event);
    const auto exit = trace.push(165);
    TEST_ASSERT_TRUE(exit.event && exit.event->cycleId == id);
}
}  // namespace
