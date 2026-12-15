#pragma once

#include "Fixture.hpp"

namespace fsm_test {

inline void all_business_routes_preserve_the_milestone_order() {
    for (int maturity = 0; maturity < 3; ++maturity) {
        for (int size = 0; size < 3; ++size) {
            Fixture f;
            f.classifier.maturity = static_cast<MaturityCategory>(maturity);
            f.classifier.size = static_cast<SizeCategory>(size);
            f.boot();
            const auto outcome = f.success();
            TEST_ASSERT_EQUAL_UINT32(1, outcome.cycleId);
            TEST_ASSERT_EQUAL_UINT32(1, *outcome.attemptId);
            TEST_ASSERT_EQUAL_UINT32(42, outcome.measurement->provenance.profileId);
            TEST_ASSERT_EQUAL_INT(maturity, static_cast<int>(outcome.route->targetBin));
            TEST_ASSERT_EQUAL_INT(maturity == 2 ? size + 1 : 0, static_cast<int>(outcome.route->businessGrade));
            const float angle[] = {-35.f, 0.f, 35.f};
            TEST_ASSERT_FLOAT_WITHIN(0.001f, angle[maturity], *outcome.guideCommandDeg);
            TEST_ASSERT_EQUAL_STRING("test-model-v1", outcome.route->modelVersion);
            TEST_ASSERT_EQUAL_UINT(1, f.classifier.calls);
            TEST_ASSERT_EQUAL_UINT(1, f.starts);
        }
    }
}

inline void passively_disarmed_and_profile_authorization_are_separate() {
    Fixture f;
    OrangeSorter disarmed;
    TEST_ASSERT_FALSE(disarmed.begin());
    for (unsigned i = 0; i < 200; ++i) {
        disarmed.tick(millis());
    }
    TEST_ASSERT_TRUE(disarmed.state() == SystemState::Uninitialized);
    TEST_ASSERT_TRUE(test_servo::writes.empty());
    for (auto origin : {CalibrationOrigin::Unspecified, CalibrationOrigin::Provisional, CalibrationOrigin::Physical}) {
        auto profile = kProfile;
        profile.origin = origin;
        Fixture unauthorized{0, profile};
        TEST_ASSERT_FALSE(unauthorized.sorter.begin());
        unauthorized.step();
        TEST_ASSERT_TRUE(test_servo::writes.empty());
    }
    auto badTiming = kPolicy;
    badTiming.holdMs = 999;
    Fixture invalid{0, kProfile, badTiming};
    TEST_ASSERT_FALSE(invalid.sorter.begin());
}

inline void occupied_startup_and_unavailable_classifier_never_attach() {
    {
        Fixture f;
        f.echo = Fixture::Echo::Fruit;
        TEST_ASSERT_TRUE(f.sorter.begin());
        f.until(SystemState::Hold, false);
        TEST_ASSERT_TRUE(test_servo::attaches.empty());
        TEST_ASSERT_FALSE(f.sorter.takeOutcome().has_value());
    }
    {
        Fixture f;
        f.classifier.ready = false;
        TEST_ASSERT_TRUE(f.sorter.begin());
        f.until(SystemState::Hold, false);
        TEST_ASSERT_TRUE(test_servo::writes.empty());
    }
}

inline void rejected_classification_and_slow_failures_never_open() {
    for (unsigned mode = 0; mode < 4; ++mode) {
        Fixture f;
        f.boot();
        f.classifier.maturity = MaturityCategory::Unknown;
        if (mode == 1) f.classifier.smuggledRoute = TargetBin::W1_Mentah;
        if (mode == 2) f.classifier.latencyUs = 4'001;
        f.admit();
        if (mode < 3) {
            f.until(mode == 2 ? SystemState::Fault : SystemState::Hold);
        } else {
            f.classifier.maturity = MaturityCategory::Mentah;
            f.until(SystemState::GuideSettling);
            f.classifier.version = "different-test-model";
            f.until(SystemState::Fault);
        }
        const auto result = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(result.has_value());
        TEST_ASSERT_FALSE(result->openAccepted);
        TEST_ASSERT_TRUE(result->measurement.has_value());
        TEST_ASSERT_EQUAL_INT(500, test_servo::pulseOn(kGatePin));
        if (mode == 2) {
            TEST_ASSERT_TRUE(result->reason == CycleReason::Timing);
        }
    }
}

inline void retired_attempt_tokens_and_untrusted_metadata_fail_closed() {
    for (unsigned caseId = 0; caseId < 3; ++caseId) {
        Fixture f;
        f.boot();
        if (caseId == 0) f.badAttempt = true;
        if (caseId == 1) f.injectStale = true;
        if (caseId == 2) {
            f.success();
            f.attemptId = 0;  // Simulates a backend mistakenly reissuing its retired first token.
            f.echo = Fixture::Echo::Fruit;
        } else {
            f.admit();
        }
        f.until(SystemState::Fault);
        const auto result = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(result.has_value());
        TEST_ASSERT_FALSE(result->measurement.has_value());
        TEST_ASSERT_FALSE(result->openAccepted);
        TEST_ASSERT_EQUAL_UINT(caseId == 2 ? 1 : 0, f.classifier.calls);
    }
}

inline void wait_for_fresh_fruit_and_real_guide_route_before_release() {
    for (const bool loseRoute : {false, true}) {
        Fixture f;
        f.boot();
        f.admit();
        f.until(SystemState::GuideSettling);
        if (loseRoute) {
            test_servo::routes[kGuidePin] = {};
            f.until(SystemState::Fault);
        } else {
            f.echo = Fixture::Echo::Empty;
            f.until(SystemState::Hold);
        }
        TEST_ASSERT_FALSE(f.sorter.takeOutcome()->openAccepted);
        TEST_ASSERT_EQUAL_INT(500, test_servo::pulseOn(kGatePin));
    }
}

inline void missed_exit_and_exclusive_deadline_never_force_close() {
    for (bool lateEmpty : {false, true}) {
        Fixture f;
        f.boot();
        f.admit();
        f.until(SystemState::WaitingSettle, false);
        const uint32_t start = f.gateOpenMs;
        while (millis() - start < 1'896u) {
            f.step();
        }
        if (lateEmpty) {
            f.echo = Fixture::Echo::Empty;
            f.lastDrainUs = micros() - 61'000;
        } else {
            f.echo = Fixture::Echo::Timeout;
        }
        const unsigned sampled = f.samples;
        f.step();
        const auto result = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(result.has_value());
        TEST_ASSERT_TRUE(result->disposition == CycleDisposition::Fault && result->reason == CycleReason::Timeout);
        TEST_ASSERT_FALSE(result->chamberExit);
        TEST_ASSERT_EQUAL_UINT(sampled, f.samples);
        TEST_ASSERT_EQUAL_INT(1500, test_servo::pulseOn(kGatePin));
        TEST_ASSERT_EQUAL_INT(1889, test_servo::pulseOn(kGuidePin));
    }
}

inline void exit_does_not_authorize_standby_without_clearance() {
    Fixture f;
    f.boot();
    f.admit();
    f.until(SystemState::WaitingClearance);
    f.permission.downstreamClear = false;
    f.until(SystemState::Fault);
    const auto result = f.sorter.takeOutcome();
    TEST_ASSERT_TRUE(result.has_value() && result->chamberExit);
    TEST_ASSERT_TRUE(result->disposition == CycleDisposition::Fault && result->reason == CycleReason::Timeout);
    TEST_ASSERT_EQUAL_UINT32(0, f.standbyStartMs);
    TEST_ASSERT_EQUAL_INT(500, test_servo::pulseOn(kGatePin));
    TEST_ASSERT_EQUAL_INT(1889, test_servo::pulseOn(kGuidePin));
}

inline void stop_holds_pwm_and_rehome_is_explicit() {
    Fixture f;
    f.boot();
    f.admit();
    f.until(SystemState::ReleasingFruit);
    for (unsigned i = 0; i < 12; ++i) f.step();
    const int heldPulse = test_servo::pulseOn(kGatePin);
    TEST_ASSERT_TRUE(heldPulse > 500 && heldPulse < 1500);
    const auto writes = test_servo::writes.size();
    f.permission.stop = true;
    f.step();
    TEST_ASSERT_TRUE(f.sorter.state() == SystemState::Fault);
    TEST_ASSERT_EQUAL_INT(heldPulse, test_servo::pulseOn(kGatePin));
    TEST_ASSERT_FALSE(f.gate.isMoving());
    TEST_ASSERT_TRUE(test_servo::detaches.empty());
    TEST_ASSERT_TRUE(f.sorter.takeOutcome().has_value());
    f.permission.stop = false;
    f.permission.rehome = false;
    TEST_ASSERT_FALSE(f.sorter.begin());
    f.step();
    TEST_ASSERT_EQUAL_UINT(writes, test_servo::writes.size());
    f.permission.rehome = true;
    f.echo = Fixture::Echo::Empty;
    TEST_ASSERT_TRUE(f.sorter.begin());
    f.until(SystemState::Idle);
    TEST_ASSERT_EQUAL_INT(500, test_servo::pulseOn(kGatePin));
    TEST_ASSERT_EQUAL_INT(1500, test_servo::pulseOn(kGuidePin));
    TEST_ASSERT_FALSE(f.sorter.takeOutcome().has_value());
}

inline void missed_cleanup_window_quarantines_attempt() {
    Fixture f;
    f.boot();
    f.admit();
    f.ignoreCancel = true;
    f.permission.stop = true;
    f.step();
    TEST_ASSERT_TRUE(f.sorter.state() == SystemState::Fault);
    TEST_ASSERT_TRUE(f.active);
    TEST_ASSERT_TRUE(f.sorter.takeOutcome().has_value());
    f.step(29'000);
    TEST_ASSERT_FALSE(f.active);
    TEST_ASSERT_EQUAL_UINT(1, f.abandons);
    TEST_ASSERT_FALSE(f.sorter.takeOutcome().has_value());
    f.permission.stop = false;
    f.echo = Fixture::Echo::Empty;
    TEST_ASSERT_TRUE(f.sorter.begin());
    f.until(SystemState::Idle);
}

inline void completion_slot_is_immutable_and_backpressures_admission() {
    Fixture f;
    f.boot();
    f.admit();
    f.until(SystemState::LoggingAndReset);
    f.step();
    for (unsigned i = 0; i < 30; ++i) f.step();
    TEST_ASSERT_TRUE(f.sorter.state() == SystemState::LoggingAndReset);
    TEST_ASSERT_FALSE(f.sorter.begin());
    TEST_ASSERT_EQUAL_UINT(1, f.starts);
    f.echo = Fixture::Echo::Fruit;
    f.until(SystemState::Fault);
    const auto first = f.sorter.takeOutcome();
    TEST_ASSERT_TRUE(first.has_value() && first->disposition == CycleDisposition::Success);
    TEST_ASSERT_EQUAL_UINT32(1, first->cycleId);
    TEST_ASSERT_FALSE(f.sorter.takeOutcome().has_value());
}

inline void clocks_and_identity_wrap_without_accepting_old_data() {
    Fixture f{static_cast<uint64_t>(UINT32_MAX - 400u) * 1000u, kProfile, kPolicy, UINT32_MAX};
    f.attemptId = UINT32_MAX - 1;
    f.boot();
    const auto first = f.success();
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, first.cycleId);
    TEST_ASSERT_EQUAL_UINT32(UINT32_MAX, *first.attemptId);
    f.attemptId = 0;  // Stage 10A wrap skips zero.
    const auto second = f.success();
    TEST_ASSERT_EQUAL_UINT32(1, second.cycleId);
    TEST_ASSERT_EQUAL_UINT32(1, *second.attemptId);
    TEST_ASSERT_EQUAL_UINT(2, f.starts);
}

inline void no_close_without_separate_gate_clearance() {
    Fixture f;
    f.boot();
    f.admit();
    f.until(SystemState::WaitingSettle);
    f.permission.gatePathClear = false;
    f.until(SystemState::Fault);
    const auto result = f.sorter.takeOutcome();
    TEST_ASSERT_TRUE(result.has_value() && result->chamberExit);
    TEST_ASSERT_TRUE(result->reason == CycleReason::Timeout);
    TEST_ASSERT_EQUAL_UINT32(0, f.gateCloseStartMs);
    TEST_ASSERT_EQUAL_INT(1500, test_servo::pulseOn(kGatePin));
}

inline void acquisition_expiry_and_slow_ok_result_never_advance() {
    for (const bool lateSlot : {false, true}) {
        Fixture f;
        f.boot();
        f.admit();
        f.readyAfterMs = lateSlot ? 0 : 2'500;
        f.pollCostUs = lateSlot ? 4'009 : 0;
        f.until(SystemState::Fault);
        const auto result = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(result && !result->measurement && !result->openAccepted);
        TEST_ASSERT_TRUE(result->reason == (lateSlot ? CycleReason::Timing : CycleReason::Timeout));
        TEST_ASSERT_EQUAL_UINT(0, f.classifier.calls);
        TEST_ASSERT_EQUAL_UINT(lateSlot ? 1 : 624, f.polls);
    }
}

inline void synchronous_return_at_old_deadline_is_not_completion() {
    {
        Fixture f;
        f.boot();
        f.admit();
        f.readyAfterMs = 2'496;
        f.returnCostUs = 4'000;
        f.until(SystemState::Fault);
        const auto result = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(result && result->reason == CycleReason::Timeout && !result->measurement);
        TEST_ASSERT_EQUAL_UINT(0, f.classifier.calls);
    }
    {
        auto policy = kPolicy;
        policy.motionTimeoutMs = 726;
        Fixture f{0, kProfile, policy};
        f.boot();
        f.admit();
        f.until(SystemState::ReleasingFruit);
        test_servo::beforeWrite = [](uint8_t pin, int pulseUs) {
            if (pin == kGatePin && pulseUs == 1500) test_clock::advance(2'000);
        };
        f.until(SystemState::Fault);
        const auto result = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(result && result->reason == CycleReason::Timeout);
        TEST_ASSERT_EQUAL_INT(1500, test_servo::pulseOn(kGatePin));
        TEST_ASSERT_TRUE(result->commandedOpen);
        TEST_ASSERT_EQUAL_UINT32(0, f.gateOpenMs);
        test_servo::beforeWrite = nullptr;
    }
    {
        auto policy = kPolicy;
        policy.motionTimeoutMs = 129;
        policy.closedAllowanceMs = 20;
        policy.downstreamClearanceMs = 100;
        Fixture f{0, kProfile, policy};
        f.classifier.readinessLatencyUs = 1'000;
        TEST_ASSERT_TRUE(f.sorter.begin());
        f.until(SystemState::Fault);
        TEST_ASSERT_TRUE(test_servo::attaches.empty());
    }
}

inline void permission_revoked_during_readiness_blocks_motion() {
    for (const auto property : {&SorterPermission::rehome, &SorterPermission::gatePathClear,
                                &SorterPermission::downstreamClear}) {
        Fixture f;
        f.classifier.revokePermissionOnReadiness = &(f.permission.*property);
        TEST_ASSERT_TRUE(f.sorter.begin());
        f.until(SystemState::Fault);
        TEST_ASSERT_TRUE(test_servo::attaches.empty());
    }
    Fixture f;
    f.boot();
    f.admit();
    f.until(SystemState::GuideSettling);
    while (millis() - f.guideReadyMs < kPolicy.guideSettleMs - 4) f.step();
    f.classifier.revokePermissionOnReadiness = &f.permission.gatePathClear;
    f.step();
    TEST_ASSERT_TRUE(f.sorter.state() == SystemState::Fault);
    const auto result = f.sorter.takeOutcome();
    TEST_ASSERT_TRUE(result && result->reason == CycleReason::Interlock && !result->openAccepted);
}

// --- Stage 10B Remediation Regression Tests (C1-C3, I1-I5, M1-M2, M5) ---

inline void fruit_detected_interlock_and_drain_failures_fault_instead_of_hold() {
    // C1a: S1 lost PWM route while in FruitDetected must Fault/Interlock, not Hold/Presence.
    {
        Fixture f;
        f.boot();
        f.echo = Fixture::Echo::Fruit;
        f.until(SystemState::FruitDetected);
        test_servo::routes[kGatePin] = {};
        f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault),
                                static_cast<uint8_t>(f.sorter.state()));
        const auto result = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(result.has_value());
        TEST_ASSERT_TRUE(result->disposition == CycleDisposition::Fault);
        TEST_ASSERT_TRUE(result->reason == CycleReason::Interlock);
        TEST_ASSERT_FALSE(result->openAccepted);
        TEST_ASSERT_FALSE(f.sorter.takeOutcome().has_value());
    }
    // C1b: S2 lost route in FruitDetected must Fault/Interlock.
    {
        Fixture f;
        f.boot();
        f.echo = Fixture::Echo::Fruit;
        f.until(SystemState::FruitDetected);
        test_servo::routes[kGuidePin] = {};
        f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault),
                                static_cast<uint8_t>(f.sorter.state()));
        const auto result = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(result && result->disposition == CycleDisposition::Fault &&
                         result->reason == CycleReason::Interlock);
    }
    // C1c: One-shot presence drain failure in FruitDetected must Fault/Sensor even when finish() drain succeeds.
    {
        Fixture f;
        f.boot();
        f.echo = Fixture::Echo::Fruit;
        f.until(SystemState::FruitDetected);
        f.refuseDrainOnce = true;
        f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault),
                                static_cast<uint8_t>(f.sorter.state()));
        const auto result = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(result && result->disposition == CycleDisposition::Fault &&
                         result->reason == CycleReason::Sensor);
    }
}

inline void interrupted_active_rehome_faults_instead_of_holding_open_gate() {
    auto startOpenGateRecovery = [](Fixture& f) {
        f.boot();
        f.admit();
        f.until(SystemState::ReleasingFruit);
        for (unsigned i = 0; i < 20; ++i) f.step();
        TEST_ASSERT_TRUE(test_servo::pulseOn(kGatePin) > 500 && test_servo::pulseOn(kGatePin) < 1500);
        f.permission.stop = true;
        f.step();
        TEST_ASSERT_TRUE(f.sorter.state() == SystemState::Fault);
        TEST_ASSERT_TRUE(f.sorter.takeOutcome().has_value());
        f.permission.stop = false;
        f.echo = Fixture::Echo::Empty;
        TEST_ASSERT_TRUE(f.sorter.begin());
        for (unsigned i = 0; i < 60 && !f.gate.isMoving(); ++i) f.step();
        TEST_ASSERT_TRUE(f.gate.isMoving());
        TEST_ASSERT_TRUE(f.sorter.state() == SystemState::Uninitialized);
    };

    // C2a: Revoking gatePathClear during GateClosing must enter Fault (not Hold with Held gate).
    {
        Fixture f;
        startOpenGateRecovery(f);
        const int heldBefore = test_servo::pulseOn(kGatePin);
        f.permission.gatePathClear = false;
        f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault),
                                static_cast<uint8_t>(f.sorter.state()));
        TEST_ASSERT_FALSE(f.gate.isMoving());
        TEST_ASSERT_EQUAL_INT(heldBefore, test_servo::pulseOn(kGatePin));
        TEST_ASSERT_TRUE(test_servo::detaches.empty());
        TEST_ASSERT_FALSE(f.sorter.takeOutcome().has_value());
    }
    // C2b: Classifier becoming unready during GateClosing must enter Fault (not Hold).
    {
        Fixture f;
        startOpenGateRecovery(f);
        f.classifier.ready = false;
        f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault),
                                static_cast<uint8_t>(f.sorter.state()));
        TEST_ASSERT_FALSE(f.gate.isMoving());
        TEST_ASSERT_TRUE(test_servo::detaches.empty());
    }
    // C2c: Arrival with arrivalCount=1 during active GateClosing must enter Fault (not Hold/StartupOccupied).
    {
        Fixture f{0, kProfile, kPolicy, 1, 1};
        startOpenGateRecovery(f);
        f.echo = Fixture::Echo::Fruit;
        for (unsigned i = 0; i < 25 && f.sorter.state() == SystemState::Uninitialized; ++i) f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault),
                                static_cast<uint8_t>(f.sorter.state()));
        TEST_ASSERT_FALSE(f.gate.isMoving());
        TEST_ASSERT_TRUE(test_servo::detaches.empty());
    }
    // C2d: During open-gate recovery while gate is still Held (not Closed), classifier unready must Fault.
    {
        Fixture f;
        f.boot();
        f.admit();
        f.until(SystemState::ReleasingFruit);
        for (unsigned i = 0; i < 20; ++i) f.step();
        f.permission.stop = true;
        f.step();
        TEST_ASSERT_TRUE(f.sorter.takeOutcome().has_value());
        f.permission.stop = false;
        f.echo = Fixture::Echo::Empty;
        f.classifier.ready = false;
        TEST_ASSERT_TRUE(f.sorter.begin());
        for (unsigned i = 0; i < 60 && f.sorter.state() == SystemState::Uninitialized; ++i) f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault),
                                static_cast<uint8_t>(f.sorter.state()));
    }
}

inline void slow_or_faulted_readiness_check_never_masked_by_classification_reject() {
    // C3a: Classifying Tick 2 slow classifier.isReady() returning false must Fault/Timing, not Hold/Classification.
    {
        Fixture f;
        f.boot();
        f.admit();
        f.until(SystemState::Classifying);
        f.step();  // Tick 1 classifies and stores labels/route.
        TEST_ASSERT_TRUE(f.sorter.state() == SystemState::Classifying);
        f.classifier.ready = false;
        f.classifier.readinessLatencyUs = 4'001;
        f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault),
                                static_cast<uint8_t>(f.sorter.state()));
        const auto result = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(result && result->disposition == CycleDisposition::Fault &&
                         result->reason == CycleReason::Timing);
        TEST_ASSERT_FALSE(result->openAccepted);
    }
    // C3b: PositioningGuide slow isReady() returning false must report Fault/Timing, not Interlock.
    {
        Fixture f;
        f.boot();
        f.admit();
        f.until(SystemState::PositioningGuide);
        f.classifier.ready = false;
        f.classifier.readinessLatencyUs = 4'001;
        f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault),
                                static_cast<uint8_t>(f.sorter.state()));
        const auto result = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(result && result->disposition == CycleDisposition::Fault &&
                         result->reason == CycleReason::Timing);
    }
    // C3c: GuideSettling slow isReady() returning false must report Fault/Timing, not Interlock.
    {
        Fixture f;
        f.boot();
        f.admit();
        f.until(SystemState::GuideSettling);
        f.classifier.ready = false;
        f.classifier.readinessLatencyUs = 4'001;
        f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault),
                                static_cast<uint8_t>(f.sorter.state()));
        const auto result = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(result && result->disposition == CycleDisposition::Fault &&
                         result->reason == CycleReason::Timing);
    }
    // C3d: ReleasingFruit slow isReady() returning false must report Fault/Timing, not Interlock.
    {
        Fixture f;
        f.boot();
        f.admit();
        f.until(SystemState::ReleasingFruit);
        f.classifier.ready = false;
        f.classifier.readinessLatencyUs = 4'001;
        f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault),
                                static_cast<uint8_t>(f.sorter.state()));
        const auto result = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(result && result->disposition == CycleDisposition::Fault &&
                         result->reason == CycleReason::Timing);
    }
}

inline void stale_tick_argument_does_not_corrupt_fault_drain_or_uptime() {
    // I1a: Caller passing lagging now during Fault drain must not underflow kDrainWindowMs.
    {
        Fixture f;
        f.boot();
        f.admit();
        f.ignoreCancel = true;
        f.permission.stop = true;
        f.step();
        TEST_ASSERT_TRUE(f.sorter.state() == SystemState::Fault);
        TEST_ASSERT_TRUE(f.active);
        TEST_ASSERT_TRUE(f.sorter.takeOutcome().has_value());
        test_clock::advance(4'000);
        const uint32_t staleArg = millis() - 10u;
        f.sorter.tick(staleArg);
        TEST_ASSERT_EQUAL_UINT(0, f.abandons);
        TEST_ASSERT_TRUE(f.active);
        for (unsigned i = 0; i < 8 && f.active; ++i) {
            test_clock::advance(4'000);
            f.sorter.tick(staleArg);
        }
        TEST_ASSERT_FALSE(f.active);
        TEST_ASSERT_EQUAL_UINT(1, f.abandons);
    }
    // I1b: Early stop fault must stamp outcome uptimeMs from monotonic millis(), not stale caller arg.
    {
        Fixture f;
        f.boot();
        f.admit();
        test_clock::advance(4'000);
        const uint32_t expectedNow = millis();
        f.permission.stop = true;
        f.sorter.tick(0);
        const auto result = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(result.has_value());
        TEST_ASSERT_EQUAL_UINT32(expectedNow, result->uptimeMs);
    }
}

inline void open_gate_recovery_resets_gate_closing_deadline() {
    // I2: Recovering from a fully open gate (90 -> 0 deg, ~724 ms slew) after initial echo timeouts
    // must reset stateSinceMs_ when entering GateClosing so a valid policy does not spuriously time out.
    auto policy = kPolicy;
    policy.motionTimeoutMs = 800;
    Fixture f{0, kProfile, policy};
    f.boot();
    f.admit();
    f.until(SystemState::WaitingSettle, false);
    f.permission.stop = true;
    f.step();
    TEST_ASSERT_TRUE(f.sorter.takeOutcome().has_value());
    TEST_ASSERT_EQUAL_INT(1500, test_servo::pulseOn(kGatePin));

    f.permission.stop = false;
    f.echo = Fixture::Echo::Timeout;
    TEST_ASSERT_TRUE(f.sorter.begin());
    for (unsigned i = 0; i < 60; ++i) f.step();
    f.echo = Fixture::Echo::Empty;
    f.until(SystemState::Idle);
    TEST_ASSERT_EQUAL_INT(500, test_servo::pulseOn(kGatePin));
    TEST_ASSERT_EQUAL_INT(1500, test_servo::pulseOn(kGuidePin));
}

inline void fault_drain_abandons_immediately_without_validated_wire_hold() {
    // I3a: Fault with hardwareFault=true (allowsWire() == false) must immediately abandon without p.poll().
    {
        Fixture f;
        f.boot();
        f.admit();
        f.ignoreCancel = true;
        f.permission.hardwareFault = true;
        f.step();
        TEST_ASSERT_TRUE(f.sorter.state() == SystemState::Fault);
        TEST_ASSERT_TRUE(f.active);
        const unsigned pollsBefore = f.polls;
        f.step();
        TEST_ASSERT_FALSE(f.active);
        TEST_ASSERT_EQUAL_UINT(1, f.abandons);
        TEST_ASSERT_EQUAL_UINT(pollsBefore, f.polls);
    }
    // I3b: Lost S1 closed PWM route during Measuring -> Fault tick must abandon without p.poll().
    {
        Fixture f;
        f.boot();
        f.admit();
        f.ignoreCancel = true;
        test_servo::routes[kGatePin] = {};
        f.step();
        TEST_ASSERT_TRUE(f.sorter.state() == SystemState::Fault);
        TEST_ASSERT_TRUE(f.active);
        const unsigned pollsBefore = f.polls;
        f.step();
        TEST_ASSERT_FALSE(f.active);
        TEST_ASSERT_EQUAL_UINT(1, f.abandons);
        TEST_ASSERT_EQUAL_UINT(pollsBefore, f.polls);
    }
}

inline void guide_command_angle_preserved_on_deadline_fault_during_positioning() {
    // I4: If final S2 PWM step writes target angle and crosses motionTimeoutMs before checkMotionWindow(),
    // CycleOutcome must still record guideCommandDeg.
    auto policy = kPolicy;
    policy.motionTimeoutMs = 450;
    Fixture f{0, kProfile, policy};
    f.classifier.maturity = MaturityCategory::Matang;  // +35 deg -> 1889 us
    f.boot();
    f.admit();
    f.until(SystemState::PositioningGuide);
    test_servo::beforeWrite = [](uint8_t pin, int pulseUs) {
        if (pin == kGuidePin && pulseUs == 1889) test_clock::advance(200'000);
    };
    f.until(SystemState::Fault);
    test_servo::beforeWrite = nullptr;
    const auto result = f.sorter.takeOutcome();
    TEST_ASSERT_TRUE(result.has_value());
    TEST_ASSERT_TRUE(result->disposition == CycleDisposition::Fault);
    TEST_ASSERT_TRUE(result->reason == CycleReason::Timeout);
    TEST_ASSERT_TRUE(result->guideCommandDeg.has_value());
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 35.0f, *result->guideCommandDeg);
    TEST_ASSERT_EQUAL_INT(1889, test_servo::pulseOn(kGuidePin));
}

inline void additive_closed_allowance_and_late_exit_gate_clearance_boundaries() {
    // Opsi 1 (Additive) validPolicy overflow/ordering rejection.
    {
        auto badSum = kPolicy;
        badSum.closedAllowanceMs = 500;
        badSum.downstreamClearanceMs = 500;
        badSum.motionTimeoutMs = 1'000;
        Fixture f{0, kProfile, badSum};
        TEST_ASSERT_FALSE(f.sorter.begin());
    }
    {
        auto overflowSum = kPolicy;
        overflowSum.closedAllowanceMs = 0x7FFFFFFEu;
        overflowSum.downstreamClearanceMs = 2u;
        overflowSum.motionTimeoutMs = 0x7FFFFFFFu;
        Fixture f{0, kProfile, overflowSum};
        TEST_ASSERT_FALSE(f.sorter.begin());
    }
    // I5.1 & I5.3: Late Exit enforces gateClearanceMs, and Rehome::Guide + WaitingClearance enforce
    // additive closedAllowanceMs + downstreamClearanceMs (400 ms).
    {
        Fixture f;
        f.boot();
        TEST_ASSERT_TRUE(f.rehomeGuideAttachMs - f.rehomeGateClosedMs >=
                         kPolicy.closedAllowanceMs + kPolicy.downstreamClearanceMs);
        f.admit();
        f.until(SystemState::WaitingSettle, false);
        while (millis() - f.gateOpenMs < kPolicy.openAllowanceMs + kPolicy.holdMs + 60u) {
            f.step();
        }
        TEST_ASSERT_TRUE(f.sorter.state() == SystemState::WaitingSettle);
        f.echo = Fixture::Echo::Empty;
        uint32_t exitObservedMs = 0;
        for (unsigned i = 0; i < 60 && !exitObservedMs; ++i) {
            f.step();
            if (f.tracker.view(millis()).state == PresenceState::Empty) {
                exitObservedMs = millis();
            }
        }
        TEST_ASSERT_TRUE(exitObservedMs != 0);
        while (millis() - exitObservedMs < kPolicy.gateClearanceMs - 8u) {
            f.step();
            TEST_ASSERT_TRUE(f.sorter.state() == SystemState::WaitingSettle);
        }
        f.until(SystemState::ClosingGate);
        TEST_ASSERT_TRUE(f.gateCloseStartMs - exitObservedMs >= kPolicy.gateClearanceMs - 4u);
        f.until(SystemState::WaitingClearance);
        while (millis() - f.clearanceStartedMs < kPolicy.closedAllowanceMs + kPolicy.downstreamClearanceMs - 4u) {
            f.step();
            TEST_ASSERT_TRUE(f.sorter.state() == SystemState::WaitingClearance);
        }
        f.until(SystemState::ReturningGuide);
        TEST_ASSERT_TRUE(f.standbyStartMs - f.clearanceStartedMs >=
                         kPolicy.closedAllowanceMs + kPolicy.downstreamClearanceMs);
        f.until(SystemState::LoggingAndReset);
        f.step();
        const auto outcome = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(outcome && outcome->disposition == CycleDisposition::Success);
    }
    // Additive rollover across uint32_t wrap.
    {
        Fixture f{static_cast<uint64_t>(UINT32_MAX - 2'000u) * 1000u};
        f.boot();
        TEST_ASSERT_TRUE(f.rehomeGuideAttachMs - f.rehomeGateClosedMs >=
                         kPolicy.closedAllowanceMs + kPolicy.downstreamClearanceMs);
        const auto outcome = f.success();
        TEST_ASSERT_TRUE(outcome.disposition == CycleDisposition::Success);
        TEST_ASSERT_TRUE(f.standbyStartMs - f.clearanceStartedMs >=
                         kPolicy.closedAllowanceMs + kPolicy.downstreamClearanceMs);
    }
}

inline void pending_outcome_blocks_begin_recovery_until_consumed() {
    // I5.2: In Fault or Hold (running_ == false), begin() must fail while outcome_ is unconsumed.
    for (const bool holdCase : {false, true}) {
        Fixture f;
        f.boot();
        if (holdCase) {
            f.classifier.maturity = MaturityCategory::Unknown;
            f.admit();
            f.until(SystemState::Hold);
        } else {
            f.admit();
            f.permission.stop = true;
            f.step();
            f.step();
            f.permission.stop = false;
            TEST_ASSERT_TRUE(f.sorter.state() == SystemState::Fault);
            TEST_ASSERT_FALSE(f.active);
        }
        f.echo = Fixture::Echo::Empty;
        TEST_ASSERT_FALSE(f.sorter.begin());
        const auto pending = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(pending.has_value());
        TEST_ASSERT_FALSE(f.sorter.takeOutcome().has_value());
        TEST_ASSERT_TRUE(f.sorter.begin());
        f.until(SystemState::Idle);
    }
}

inline void release_open_failure_closing_fault_and_standby_fault_contain_safely() {
    // S04a: gate.commandOpen() fails immediately AFTER tracker.authorizeExit() -> Fault/Actuator,
    // openAccepted=false, and release marker rolled back (tracker reset to Unknown).
    {
        Fixture f;
        f.boot();
        f.admit();
        f.until(SystemState::GuideSettling);
        static bool dropped = false;
        dropped = false;
        f.onPermissionRead = [](Fixture* fx) {
            if (!dropped && fx->tracker.view(millis()).state == PresenceState::AwaitingExit) {
                dropped = true;
                test_servo::routes[kGatePin] = {};
            }
        };
        f.until(SystemState::Fault);
        f.onPermissionRead = nullptr;
        TEST_ASSERT_TRUE(dropped);
        const auto result = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(result && result->disposition == CycleDisposition::Fault &&
                         result->reason == CycleReason::Actuator &&
                         !result->openAccepted && !result->commandedOpen && !result->chamberExit);
        TEST_ASSERT_TRUE(f.tracker.view(millis()).state == PresenceState::Unknown);
    }
    // S09: Lost gatePathClear during ClosingGate faults without moving S2.
    {
        Fixture f;
        f.boot();
        f.admit();
        f.until(SystemState::ClosingGate);
        f.step();
        const int guidePulse = test_servo::pulseOn(kGuidePin);
        f.permission.gatePathClear = false;
        f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault),
                                static_cast<uint8_t>(f.sorter.state()));
        TEST_ASSERT_EQUAL_INT(guidePulse, test_servo::pulseOn(kGuidePin));
        TEST_ASSERT_FALSE(f.gate.isMoving());
        TEST_ASSERT_FALSE(f.guide.isMoving());
        const auto result = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(result && result->disposition == CycleDisposition::Fault &&
                         result->reason == CycleReason::Interlock && result->chamberExit);
    }
    // S11: S2 route loss during ReturningGuide faults without emitting Success.
    {
        Fixture f;
        f.boot();
        f.admit();
        f.until(SystemState::ReturningGuide);
        f.step();
        test_servo::routes[kGuidePin] = {};
        f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault),
                                static_cast<uint8_t>(f.sorter.state()));
        const auto result = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(result && result->disposition == CycleDisposition::Fault &&
                         result->reason == CycleReason::Actuator && result->chamberExit);
    }
}

inline void minor_fail_fast_gate_halt_priority_and_measuring_guide_standby_checks() {
    // M1: Halted gate (!isMoving() while not at Open) in ReleasingFruit fails fast with Actuator.
    {
        Fixture f;
        f.boot();
        f.admit();
        f.until(SystemState::ReleasingFruit);
        f.step();
        f.gate.holdCommand();
        f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault),
                                static_cast<uint8_t>(f.sorter.state()));
        const auto result = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(result && result->disposition == CycleDisposition::Fault &&
                         result->reason == CycleReason::Actuator && result->openAccepted && !result->commandedOpen);
    }
    // M2: Unified reason priority when hardwareFault coincides with timing gap overrun -> Actuator.
    {
        Fixture f;
        f.boot();
        f.admit();
        f.permission.hardwareFault = true;
        f.step(6'000);
        const auto result = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(result && result->disposition == CycleDisposition::Fault &&
                         result->reason == CycleReason::Actuator);
    }
    // M5: Measuring checks guideAt(kStandby) consistently (not merely !isMoving).
    {
        Fixture f;
        f.boot();
        f.admit();
        TEST_ASSERT_TRUE(f.guide.commandBin(TargetBin::W3_Matang) == hardware::ActuatorError::Ok);
        f.guide.tick(millis());
        f.guide.tick(millis() + 15u);
        f.guide.holdCommand();
        TEST_ASSERT_FALSE(f.guide.isMoving());
        TEST_ASSERT_TRUE(f.guide.isReady());
        TEST_ASSERT_TRUE(f.guide.currentAngleDeg() != 0.0f);
        f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault),
                                static_cast<uint8_t>(f.sorter.state()));
        const auto result = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(result && result->disposition == CycleDisposition::Fault &&
                         result->reason == CycleReason::Interlock);
    }
}

inline void unexpected_empty_with_lost_route_faults_instead_of_hold() {
    // Pass-2 Imp #1 (F05): Lost S1 PWM route coinciding on the exact tick a debounced unexpectedEmpty fires.
    Fixture f;
    f.boot();
    f.admit();
    f.until(SystemState::GuideSettling);
    f.echo = Fixture::Echo::Empty;
    while (f.tracker.view(millis()).lastEcho != PresenceEcho::EmptyRange) {
        f.step();
    }
    // Advance to right before the second Empty ping becomes due (>= 61,000 us), then drop S1 route.
    while (micros() - f.lastDrainUs < 57'000u) {
        f.step();
    }
    test_servo::routes[kGatePin] = {};
    f.step();  // Second Empty ping fires unexpectedEmpty on the same tick S1 route is lost.
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault),
                            static_cast<uint8_t>(f.sorter.state()));
    const auto result = f.sorter.takeOutcome();
    TEST_ASSERT_TRUE(result && result->disposition == CycleDisposition::Fault &&
                     result->reason == CycleReason::Interlock && !result->openAccepted);
}

inline void route_lost_faulted_actuator_during_recovery_never_enters_hold() {
    // Pass-2 Imp #2: With S2 at standby (W2 = 0 deg) and S1 in GateState::Fault (lost route during release),
    // interrupted recovery before Rehome::Gate attaches S1 must enter Fault, never Hold.
    Fixture f;
    f.classifier.maturity = MaturityCategory::SetengahMatang;  // W2 = 0 deg (guide stays at standby).
    f.boot();
    f.admit();
    f.until(SystemState::ReleasingFruit);
    for (unsigned i = 0; i < 10; ++i) f.step();
    test_servo::routes[kGatePin] = {};
    f.step();  // Gate enters GateState::Fault, sorter enters SystemState::Fault.
    TEST_ASSERT_TRUE(f.sorter.state() == SystemState::Fault);
    TEST_ASSERT_TRUE(f.gate.state() == hardware::GateState::Fault);
    TEST_ASSERT_TRUE(f.sorter.takeOutcome().has_value());

    f.echo = Fixture::Echo::Fruit;
    TEST_ASSERT_TRUE(f.sorter.begin());
    while (f.sorter.state() == SystemState::Uninitialized) {
        f.step();
    }
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault),
                            static_cast<uint8_t>(f.sorter.state()));
}

inline void measuring_overrun_and_fault_drain_overrun_immediately_abandon() {
    // Pass-2 Imp #3a: Gap > 10,000 us (TickTiming::Overrun) in Measuring must abandon immediately,
    // not leave active=true for a subsequent Fault tick to call p.poll().
    {
        Fixture f;
        f.boot();
        f.admit();
        f.ignoreCancel = true;
        f.step(10'001);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault),
                                static_cast<uint8_t>(f.sorter.state()));
        TEST_ASSERT_FALSE(f.active);
        TEST_ASSERT_EQUAL_UINT(1, f.abandons);
        const unsigned pollsAfter = f.polls;
        f.step(4'000);
        TEST_ASSERT_EQUAL_UINT(pollsAfter, f.polls);
    }
    // Pass-2 Imp #3b: Measuring poll returning > 8,000 us (TickTiming::Overrun) must abandon immediately.
    {
        Fixture f;
        f.boot();
        f.admit();
        f.ignoreCancel = true;
        f.pollCostUs = 8'001;
        f.step(4'000);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault),
                                static_cast<uint8_t>(f.sorter.state()));
        TEST_ASSERT_FALSE(f.active);
        TEST_ASSERT_EQUAL_UINT(1, f.abandons);
    }
    // Pass-2 Imp #3c: Fault-drain p.poll() exceeding 8,000 us (Overrun) must immediately abandon in same tick.
    {
        Fixture f;
        f.boot();
        f.admit();
        f.ignoreCancel = true;
        f.permission.stop = true;
        f.step(4'000);  // Healthy stop into Fault while active remains true.
        TEST_ASSERT_TRUE(f.sorter.state() == SystemState::Fault);
        TEST_ASSERT_TRUE(f.active);
        f.pollCostUs = 8'001;
        f.step(4'000);
        TEST_ASSERT_FALSE(f.active);
        TEST_ASSERT_EQUAL_UINT(1, f.abandons);
    }
}

}  // namespace fsm_test
