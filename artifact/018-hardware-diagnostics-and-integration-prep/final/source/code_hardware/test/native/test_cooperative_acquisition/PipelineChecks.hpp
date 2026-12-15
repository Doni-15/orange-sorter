#pragma once

#include "Fixtures.hpp"

namespace cooperative_test {

inline void test_capture_noise_rollover_and_cutoff() {
    using hardware::detail::EchoCapture;
    for (const uint32_t origin : {123u, UINT32_MAX - 100u}) {
        for (const uint32_t fallOffset : {29'999u, 30'000u, 30'001u}) {
            EchoCapture capture;
            capture.begin(77, origin);
            capture.edge(76, true, origin + 10u, 0);
            capture.edge(77, true, origin - 1u, 0);
            capture.edge(77, false, origin + 100u, 0);
            TEST_ASSERT_FALSE(capture.snapshot().has_value());
            capture.edge(77, true, origin + 200u, 0);
            capture.edge(77, false, origin + fallOffset, 21);
            if (fallOffset < 30'000) {
                TEST_ASSERT_TRUE(capture.snapshot().has_value());
                TEST_ASSERT_EQUAL_UINT32(fallOffset - 200, capture.snapshot()->widthUs);
                capture.edge(77, false, origin + fallOffset + 1u, 22);
                TEST_ASSERT_EQUAL_UINT32(21, capture.snapshot()->capturedAtMs);
            } else {
                TEST_ASSERT_FALSE(capture.snapshot().has_value());
            }
            capture.cancel();
            capture.begin(78, origin + 50'000u);
            capture.edge(77, true, origin + 50'001u, 0);
            capture.edge(78, false, origin + 50'002u, 0);
            TEST_ASSERT_FALSE(capture.snapshot().has_value());
        }
    }

    EchoCapture noisy;
    noisy.begin(1, 0);
    noisy.edge(1, true, 10, 0);
    noisy.edge(1, true, 20, 0);
    noisy.edge(1, false, 900, 0);
    TEST_ASSERT_FALSE(noisy.snapshot().has_value());
}

inline void test_shared_ownership_timeout_cancel_and_clean_recovery() {
    reset(UINT32_MAX - 50'000ull);
    FakeEcho echo;
    UltrasonicSampler sampler{echo.port()};
    TEST_ASSERT_TRUE(sampler.begin() == SizeSensorError::Ok);
    TEST_ASSERT_FALSE(sampler.pollCapturedPresence().has_value());
    test_clock::advance(60'999);
    TEST_ASSERT_FALSE(sampler.pollCapturedPresence().has_value());
    TEST_ASSERT_EQUAL_UINT(0, echo.starts);
    test_clock::advance(1);
    TEST_ASSERT_FALSE(sampler.pollCapturedPresence().has_value());
    TEST_ASSERT_EQUAL_UINT(1, echo.starts);
    TEST_ASSERT_FALSE(sampler.reserveForMeasurement());
    TEST_ASSERT_TRUE(sampler.startCapturedSize(sampleProfile().size) == SizeSensorError::OutOfRange);
    TEST_ASSERT_TRUE(sampler.cancelCapture());
    TEST_ASSERT_FALSE(echo.active);

    test_clock::advance(60'999);
    sampler.pollCapturedPresence();
    TEST_ASSERT_EQUAL_UINT(1, echo.starts);
    test_clock::advance(1);
    echo.providePulse = false;
    sampler.pollCapturedPresence();
    TEST_ASSERT_EQUAL_UINT(2, echo.starts);
    test_clock::advance(29'999);
    TEST_ASSERT_FALSE(sampler.pollCapturedPresence().has_value());
    test_clock::advance(1);
    const auto timeout = sampler.pollCapturedPresence();
    TEST_ASSERT_TRUE(timeout.has_value());
    TEST_ASSERT_TRUE(timeout->status == SizeSensorError::EchoTimeout);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, timeout->distanceMm);

    const uint64_t returnedUs = test_clock::nowUs;
    TEST_ASSERT_TRUE(sampler.reserveForMeasurement());
    TEST_ASSERT_TRUE(sampler.startCapturedSize(sampleProfile().size) == SizeSensorError::Ok);
    echo.providePulse = true;
    TEST_ASSERT_FALSE(sampler.pollCapturedPresence().has_value());
    models::SizeReading out{};
    for (unsigned i = 0; i < 120; ++i) {
        const auto status = sampler.pollCapturedSize(out);
        if (status) {
            TEST_ASSERT_TRUE(*status == SizeSensorError::Ok);
            break;
        }
        test_clock::advance(3'000);
    }
    TEST_ASSERT_TRUE(out.valid);
    TEST_ASSERT_EQUAL_UINT(7, echo.starts);
    TEST_ASSERT_TRUE(echo.triggers[2] - returnedUs >= 61'000u);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 102.9f, out.rawDistanceMm);
    const float expected = (165.f * 165.f - 102.9f * 102.9f) / (102.9f + 165.f * 0.819152f);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, expected, out.estimatedDiameterMm);
    sampler.releaseMeasurement();
    TEST_ASSERT_FALSE(sampler.pollCapturedPresence().has_value());
    TEST_ASSERT_EQUAL_UINT(7, echo.starts);
}

inline void test_capture_stop_failure_blocks_reuse() {
    reset();
    FakeEcho echo;
    UltrasonicSampler sampler{echo.port()};
    TEST_ASSERT_TRUE(sampler.begin() == SizeSensorError::Ok);
    test_clock::advance(61'000);
    sampler.pollCapturedPresence();
    echo.stopSucceeds = false;
    TEST_ASSERT_FALSE(sampler.cancelCapture());
    TEST_ASSERT_FALSE(sampler.reserveForMeasurement());
    test_clock::advance(61'000);
    const auto unavailable = sampler.pollCapturedPresence();
    TEST_ASSERT_TRUE(unavailable.has_value());
    TEST_ASSERT_TRUE(unavailable->status == SizeSensorError::NotInitialized);
    TEST_ASSERT_EQUAL_UINT(1, echo.starts);
    echo.stopSucceeds = true;
    TEST_ASSERT_TRUE(sampler.begin() == SizeSensorError::Ok);
    test_clock::advance(61'000);
    sampler.pollCapturedPresence();
    TEST_ASSERT_EQUAL_UINT(2, echo.starts);
}

inline void test_pipeline_profile_snapshot_and_repeated_cycles() {
    reset(static_cast<uint64_t>(UINT32_MAX - 500u) * 1000);
    hardware::ColorSensor color;
    beginColor(color);
    tcs.constantCounts = true;
    FakeEcho echo;
    UltrasonicSampler size{echo.port()};
    TEST_ASSERT_TRUE(size.begin() == SizeSensorError::Ok);
    Control control;
    CooperativeAcquisition pipeline{color, size, Control::read, &control};
    for (unsigned i = 1; i <= 6; ++i) {
        auto profile = sampleProfile();
            test_clock::advance(61'000);
        TEST_ASSERT_TRUE(pipeline.start(profile));
        TEST_ASSERT_FALSE(pipeline.start(profile));
        TEST_ASSERT_FALSE(size.pollCapturedPresence().has_value());
            TEST_ASSERT_EQUAL_UINT((i - 1) * 5, echo.starts);
        profile.profileId = 99;
        profile.size.d0Mm = 0;
        const auto result = run(pipeline);
        TEST_ASSERT_TRUE(result.error == AcquisitionError::Ok);
        TEST_ASSERT_TRUE(result.measurement.complete && result.calibratedColor.valid);
        TEST_ASSERT_EQUAL_UINT32(41, result.measurement.provenance.profileId);
        TEST_ASSERT_EQUAL_UINT32(i, result.measurement.sequenceId);
        TEST_ASSERT_EQUAL_UINT16(200, result.measurement.color.red);
        TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.2f, result.calibratedColor.red);
        TEST_ASSERT_EQUAL_UINT(i * 5, echo.starts);
        TEST_ASSERT_FALSE(pipeline.poll().has_value());
    }
}

inline void test_pipeline_timeout_overrun_rejects_even_successful_words() {
    for (const uint32_t elapsed : {4000u, 4001u, 8000u, 8001u}) {
        reset();
        hardware::ColorSensor color;
        beginColor(color);
        FakeEcho echo;
        UltrasonicSampler size{echo.port()};
        size.begin();
        Control control;
        CooperativeAcquisition pipeline{color, size, Control::read, &control};
        TEST_ASSERT_TRUE(pipeline.start(sampleProfile()));
        tcs.intraTransactionDelay = 9;  // First RGBC word, ACKed by the model.
        tcs.additionalDelayUs = elapsed - 50;
        const auto result = run(pipeline);
        const auto expected = elapsed == 4000 ? AcquisitionError::Ok : AcquisitionError::TimingViolation;
        TEST_ASSERT_TRUE(result.error == expected);
        TEST_ASSERT_EQUAL(elapsed == 4000, result.measurement.complete);
        TEST_ASSERT_EQUAL_UINT(elapsed == 4000 ? 5 : 0, echo.starts);
        TEST_ASSERT_EQUAL(elapsed <= 8000, color.isReady());
    }
}

inline void test_pipeline_stop_in_each_phase_and_fault_priority() {
    for (const unsigned stopAfter : {0u, 2u, 4u, 7u, 10u, 94u, 95u, 96u}) {
        reset();
        hardware::ColorSensor color;
        beginColor(color);
        FakeEcho echo;
        UltrasonicSampler size{echo.port()};
        size.begin();
        Control control;
        CooperativeAcquisition pipeline{color, size, Control::read, &control};
        TEST_ASSERT_TRUE(pipeline.start(sampleProfile()));
        while (tcs.transactions < std::min(stopAfter, 95u) || (stopAfter > 95 && echo.starts == 0)) {
            const uint64_t tick = test_clock::nowUs;
            TEST_ASSERT_FALSE(pipeline.poll().has_value());
            advanceTick(tick);
        }
        control.stopAtUs = test_clock::nowUs;
        const auto stopped = run(pipeline);
        TEST_ASSERT_TRUE(stopped.error == AcquisitionError::Cancelled);
        TEST_ASSERT_FALSE(stopped.measurement.complete);
        TEST_ASSERT_FALSE(stopped.calibratedColor.valid);
        TEST_ASSERT_FALSE(echo.active);
        TEST_ASSERT_EQUAL_UINT32(control.stopAtUs, *pipeline.inhibitedAtUs());
        TEST_ASSERT_EQUAL_UINT8(3, tcs.enable);
        if (stopAfter == 4 || stopAfter == 7 || stopAfter == 10) {
            TEST_ASSERT_EQUAL_UINT(stopAfter + 2, tcs.transactions);
        }
        TEST_ASSERT_FALSE(pipeline.poll().has_value());
    }

    for (const uint32_t elapsed : {2'499'000u, 2'500'000u, 2'501'000u}) {
        reset();
        hardware::ColorSensor color;
        beginColor(color);
        FakeEcho echo;
        UltrasonicSampler size{echo.port()};
        size.begin();
        Control control;
        CooperativeAcquisition pipeline{color, size, Control::read, &control};
        TEST_ASSERT_TRUE(pipeline.start(sampleProfile()));
        TEST_ASSERT_FALSE(pipeline.poll().has_value());
        test_clock::advance(elapsed - 50u);
        control.stopAtUs = test_clock::nowUs;
        const auto stopped = run(pipeline);
        TEST_ASSERT_TRUE(stopped.error == (elapsed >= 2'500'000u ? AcquisitionError::DeadlineExceeded :
                                          AcquisitionError::Cancelled));
        TEST_ASSERT_FALSE(stopped.measurement.complete);
        TEST_ASSERT_EQUAL_UINT(0, echo.starts);
    }
}

inline void test_stop_during_wire_does_not_retry_or_publish() {
    for (const uint32_t duration : {1'200u, 4'009u}) {
        reset();
        hardware::ColorSensor color;
        beginColor(color);
        FakeEcho echo;
        UltrasonicSampler size{echo.port()};
        size.begin();
        Control control;
        CooperativeAcquisition pipeline{color, size, Control::read, &control};
        TEST_ASSERT_TRUE(pipeline.start(sampleProfile()));
        for (unsigned i = 0; i < 100 && tcs.transactions < 8; ++i) {
            const uint64_t tick = test_clock::nowUs;
            TEST_ASSERT_FALSE(pipeline.poll().has_value());
            advanceTick(tick);
        }
        TEST_ASSERT_EQUAL_UINT(8, tcs.transactions);
        const uint64_t callStartedUs = test_clock::nowUs;
        control.stopAtUs = callStartedUs + 900;
        tcs.intraTransactionDelay = 9;
        tcs.additionalDelayUs = duration - 50;
        const auto result = run(pipeline);
        TEST_ASSERT_TRUE(result.error == AcquisitionError::Cancelled);
        TEST_ASSERT_FALSE(result.measurement.complete);
        TEST_ASSERT_EQUAL_UINT32(duration - 900, *pipeline.inhibitedAtUs() - control.stopAtUs);
        TEST_ASSERT_EQUAL_UINT(11, tcs.transactions);
        TEST_ASSERT_EQUAL_UINT(0, echo.starts);
        TEST_ASSERT_TRUE(color.isReady());
        TEST_ASSERT_FALSE(pipeline.poll().has_value());
    }
}

inline void test_slow_echo_drain_is_included_in_tick_grade() {
    reset();
    hardware::ColorSensor color;
    beginColor(color);
    FakeEcho echo;
    UltrasonicSampler size{echo.port()};
    size.begin();
    Control control;
    CooperativeAcquisition pipeline{color, size, Control::read, &control};
    TEST_ASSERT_TRUE(pipeline.start(sampleProfile()));
    for (unsigned i = 0; i < 650 && !echo.active; ++i) {
        const uint64_t tick = test_clock::nowUs;
        TEST_ASSERT_FALSE(pipeline.poll().has_value());
        advanceTick(tick);
    }
    TEST_ASSERT_TRUE(echo.active);
    control.stopAtUs = test_clock::nowUs;
    echo.stopDelayUs = 4'001;
    const auto result = run(pipeline);
    TEST_ASSERT_TRUE(result.error == AcquisitionError::Cancelled);
    TEST_ASSERT_FALSE(result.measurement.complete);
    TEST_ASSERT_TRUE(pipeline.lastTiming() == TickTiming::Overrun);
    TEST_ASSERT_FALSE(echo.active);
}

inline void test_pipeline_nack_delay_and_release_inhibit_loss() {
    reset();
    hardware::ColorSensor color;
    beginColor(color);
    FakeEcho echo;
    UltrasonicSampler size{echo.port()};
    size.begin();
    Control control;
    CooperativeAcquisition pipeline{color, size, Control::read, &control};
    TEST_ASSERT_TRUE(pipeline.start(sampleProfile()));
    tcs.faultTransaction = 9;
    tcs.fault = stage5_test::TcsExposureModel::Fault::Nack;
    tcs.intraTransactionDelay = 9;
    tcs.additionalDelayUs = 3959;  // NACK with the prior checkpoint's delayed-bus witness.
    const auto result = run(pipeline);
    TEST_ASSERT_TRUE(result.error == AcquisitionError::TimingViolation);
    TEST_ASSERT_FALSE(result.measurement.complete);
    TEST_ASSERT_EQUAL_UINT(11, tcs.transactions);  // Failure plus two checked restore operations.
    TEST_ASSERT_EQUAL_UINT(0, echo.starts);
    TEST_ASSERT_FALSE(color.isReady());

    TEST_ASSERT_TRUE(color.begin() == ColorSensorError::Ok);
    tcs.startObservation();
    tcs.faultTransaction = 0;
    tcs.intraTransactionDelay = 0;
    TEST_ASSERT_TRUE(pipeline.start(sampleProfile()));
    for (unsigned i = 0; i < 4; ++i) {
        TEST_ASSERT_FALSE(pipeline.poll().has_value());
        test_clock::advance(4'000);
    }
    control.hold.releaseInhibited = false;
    const auto denied = run(pipeline);
    TEST_ASSERT_TRUE(denied.error == AcquisitionError::InterlockLost);
    TEST_ASSERT_FALSE(denied.measurement.complete);
    TEST_ASSERT_EQUAL_UINT(4, tcs.transactions);  // No Wire cleanup pulse after loss of hold policy.
    TEST_ASSERT_FALSE(color.isReady());
}

inline void test_pre_dispatch_elapsed_blocks_new_wire() {
    reset();
    hardware::ColorSensor color;
    beginColor(color);
    FakeEcho echo;
    UltrasonicSampler size{echo.port()};
    size.begin();
    Control control;
    CooperativeAcquisition pipeline{color, size, Control::read, &control};
    TEST_ASSERT_TRUE(pipeline.start(sampleProfile()));
    control.lagBeforeControlUs = 8'001;
    const auto result = run(pipeline);
    TEST_ASSERT_TRUE(result.error == AcquisitionError::TimingViolation);
    TEST_ASSERT_TRUE(pipeline.lastTiming() == TickTiming::Overrun);
    TEST_ASSERT_EQUAL_UINT(0, tcs.transactions);
}

inline hardware::ColorSensor* waitingForCancel = nullptr;

inline void test_observed_late_overrun_blocks_wire_restore() {
    reset();
    hardware::ColorSensor color;
    beginColor(color);
    FakeEcho echo;
    UltrasonicSampler size{echo.port()};
    size.begin();
    Control control;
    CooperativeAcquisition pipeline{color, size, Control::read, &control};
    TEST_ASSERT_TRUE(pipeline.start(sampleProfile()));
    tcs.intraTransactionDelay = 9;
    tcs.additionalDelayUs = 3'959;
    waitingForCancel = &color;
    test_clock::beforeMicros = [] {
        if (waitingForCancel->batchFault()) {
            test_clock::beforeMicros = nullptr;
            test_clock::advance(4'100);  // Interrupt after cancellation but before dispatching restore.
        }
    };
    const auto result = run(pipeline);
    test_clock::beforeMicros = nullptr;
    waitingForCancel = nullptr;
    TEST_ASSERT_TRUE(result.error == AcquisitionError::TimingViolation);
    TEST_ASSERT_TRUE(pipeline.lastTiming() == TickTiming::Overrun);
    TEST_ASSERT_EQUAL_UINT(9, tcs.transactions);
    TEST_ASSERT_FALSE(color.isReady());
}

}  // namespace cooperative_test
