#pragma once

#include "application/MeasurementAcquisition.hpp"
#include "config/HardwareConfig.hpp"

namespace {
using AcquisitionStatus = AcquisitionError;
using ColorStatus = hardware::ColorSensorError;

constexpr test_gpio::Echo kFruitPulse{0, 200, 600};
constexpr test_gpio::Echo kEmptyPulse{0, 200, 960};
constexpr test_gpio::Echo kStuckLow{};
constexpr test_gpio::Echo kStuckHigh{std::nullopt, 0, 0};

void queuePings(unsigned count = 1, test_gpio::Echo frame = kFruitPulse) {
    for (unsigned i = 0; i < count; ++i) {
        test_gpio::state.scriptedEchoes.push_back(frame);
    }
}

void assertGpioTrace(unsigned expectedPings) {
    using Op = test_gpio::Operation;
    const auto& calls = test_gpio::state.calls;
    TEST_ASSERT_EQUAL_UINT(expectedPings * 4, calls.size());
    for (unsigned at = 0; at < calls.size(); at += 4) {
        const auto& lowBefore = calls[at];
        const auto& high = calls[at + 1];
        const auto& lowAfter = calls[at + 2];
        const auto& pulse = calls[at + 3];
        for (const auto& call : {lowBefore, high, lowAfter}) {
            TEST_ASSERT_TRUE(call.operation == Op::Write);
            TEST_ASSERT_EQUAL_UINT8(5, call.pin);
        }
        TEST_ASSERT_EQUAL_UINT8(LOW, lowBefore.value);
        TEST_ASSERT_EQUAL_UINT8(HIGH, high.value);
        TEST_ASSERT_EQUAL_UINT8(LOW, lowAfter.value);
        TEST_ASSERT_EQUAL_UINT32(2, high.atUs - lowBefore.atUs);
        TEST_ASSERT_EQUAL_UINT32(10, lowAfter.atUs - high.atUs);
        TEST_ASSERT_TRUE(pulse.operation == Op::PulseIn);
        TEST_ASSERT_EQUAL_UINT8(HIGH, pulse.value);
        TEST_ASSERT_EQUAL_UINT8(18, pulse.pin);
        TEST_ASSERT_EQUAL_UINT32(30000, pulse.timeoutUs);
        TEST_ASSERT_EQUAL_UINT32(0, pulse.atUs - lowAfter.atUs);
        if (at > 0) {
            TEST_ASSERT_TRUE(lowBefore.atUs - calls[at - 1].finishedAtUs >= 61000);
        }
    }
    TEST_ASSERT_EQUAL_UINT8(LOW, test_gpio::state.levels[5]);
    TEST_ASSERT_TRUE(test_gpio::state.scriptedEchoes.empty());
    TEST_ASSERT_FALSE(test_gpio::state.echoScriptExhausted);
}

struct SensorFixture {
    UltrasonicSampler sensor;

    void start() {
        TEST_ASSERT_TRUE(sensor.begin() == SizeSensorError::Ok);
        auto& gpio = test_gpio::state;
        TEST_ASSERT_EQUAL_UINT8(OUTPUT, gpio.modes[5]);
        TEST_ASSERT_EQUAL_UINT8(INPUT, gpio.modes[18]);
        TEST_ASSERT_EQUAL_UINT8(LOW, gpio.levels[5]);
        gpio.calls.clear();
        gpio.useEchoScript = true;
        test_clock::waitedUs = static_cast<uint32_t>(test_clock::nowUs);
    }

    PresenceSample pollAfter(uint32_t us, test_gpio::Echo frame = kFruitPulse,
                             SizeSensorError expected = SizeSensorError::Ok) {
        const auto before = test_gpio::state.calls.size();
        test_clock::advance(us);
        queuePings(1, frame);
        const auto sample = sensor.tryReadPresence();
        TEST_ASSERT_TRUE(sample);
        TEST_ASSERT_TRUE(sample->status == expected);
        TEST_ASSERT_EQUAL_UINT32(millis(), sample->capturedAtMs);
        TEST_ASSERT_EQUAL_UINT(before + 4, test_gpio::state.calls.size());
        return *sample;
    }
};

void test_raw_due_boundaries_faults_and_no_catch_up() {
    // Construction and first guard are exercised before driver initialization.
    UltrasonicSampler uninitialized;
    test_clock::advance(61000);
    const auto withoutPins = uninitialized.tryReadPresence();
    TEST_ASSERT_TRUE(withoutPins && withoutPins->status == SizeSensorError::NotInitialized);
    TEST_ASSERT_TRUE(test_gpio::state.calls.empty());
    TEST_ASSERT_FALSE(uninitialized.tryReadPresence());

    SensorFixture fixture;
    fixture.start();
    TEST_ASSERT_FALSE(fixture.sensor.tryReadPresence());
    test_clock::advance(60999);
    TEST_ASSERT_FALSE(fixture.sensor.tryReadPresence());
    TEST_ASSERT_TRUE(test_gpio::state.calls.empty());
    const auto one = fixture.pollAfter(1);
    TEST_ASSERT_EQUAL_UINT32(1, one.pingId);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 102.9f, one.distanceMm);

    const auto fast = fixture.pollAfter(61001, kStuckHigh, SizeSensorError::EchoTimeout);
    TEST_ASSERT_EQUAL_UINT32(2, fast.pingId);
    TEST_ASSERT_EQUAL_FLOAT(0, fast.distanceMm);
    TEST_ASSERT_FALSE(fixture.sensor.tryReadPresence());
    const auto stuck = fixture.pollAfter(61000, kStuckLow, SizeSensorError::EchoTimeout);
    TEST_ASSERT_EQUAL_UINT32(3, stuck.pingId);
    TEST_ASSERT_EQUAL_FLOAT(0, stuck.distanceMm);
    fixture.pollAfter(61000, {0, 0, 10}, SizeSensorError::BelowDeadZone);
    const auto recovery = fixture.pollAfter(610000);
    TEST_ASSERT_EQUAL_UINT32(5, recovery.pingId);
    for (unsigned attempt = 0; attempt < 20; ++attempt) {
        TEST_ASSERT_FALSE(fixture.sensor.tryReadPresence());
    }
    assertGpioTrace(5);
}

void test_guard_crosses_micros_and_ms_rollovers_with_timeouts() {
    for (const uint64_t epoch : {uint64_t{UINT32_MAX} - 55000,
                                 uint64_t{UINT32_MAX} * 1000 - 55000}) {
        test_gpio::state = {};
        test_clock::nowUs = epoch;
        SensorFixture fixture;
        fixture.start();
        test_clock::advance(60999);
        TEST_ASSERT_FALSE(fixture.sensor.tryReadPresence());
        fixture.pollAfter(1, kStuckLow, SizeSensorError::EchoTimeout);
        test_clock::advance(60999);
        TEST_ASSERT_FALSE(fixture.sensor.tryReadPresence());
        fixture.pollAfter(1);
        assertGpioTrace(2);
    }
}

void test_batch_and_raw_share_guard_after_each_return() {
    for (const auto beforeFault : {0u, 4u, 5u}) {
        test_gpio::state = {};
        SensorFixture fixture;
        fixture.start();
        fixture.pollAfter(61000);
        const auto beforeBatch = test_clock::waitedUs;
        models::SizeReading size{};
        queuePings(beforeFault);
        if (beforeFault < 5) {
            queuePings(1, kStuckLow);
        }
        const auto error = fixture.sensor.readSize(kProfile.chamber, size);
        TEST_ASSERT_TRUE(error == (beforeFault < 5 ? SizeSensorError::EchoTimeout : SizeSensorError::Ok));
        TEST_ASSERT_EQUAL(beforeFault == 5, size.valid);
        TEST_ASSERT_EQUAL_UINT32(61000, test_gpio::state.calls[4].atUs - beforeBatch);
        TEST_ASSERT_FALSE(fixture.sensor.tryReadPresence());
        const auto beforeSecondBatch = test_clock::waitedUs;
        const auto secondBatchStart = test_gpio::state.calls.size();
        queuePings(5);
        TEST_ASSERT_TRUE(fixture.sensor.readSize(kProfile.chamber, size) == SizeSensorError::Ok);
        TEST_ASSERT_EQUAL_UINT32(61000, test_gpio::state.calls[secondBatchStart].atUs - beforeSecondBatch);
        test_clock::advance(60999);
        TEST_ASSERT_FALSE(fixture.sensor.tryReadPresence());
        fixture.pollAfter(1);
        // Invalid profile returns without ECHO, but also conservatively rebases raw due.
        test_clock::advance(61000);
        TEST_ASSERT_TRUE(fixture.sensor.readSize({}, size) == SizeSensorError::OutOfRange);
        TEST_ASSERT_FALSE(size.valid);
        TEST_ASSERT_FALSE(fixture.sensor.tryReadPresence());
        fixture.pollAfter(61000);
        assertGpioTrace(1 + (beforeFault == 5 ? 5 : beforeFault + 1) + 5 + 2);
    }
}

struct SharedSession {
    SensorFixture fixture;
    FruitPresenceTracker presence{kProfile, kPolicy};
    unsigned colorCalls = 0;
    unsigned batchCalls = 0;
    uint32_t colorDelayUs = 70000;
    uint32_t schedulerDelayUs = 0;
    uint32_t returnDelayUs = 0;
    ColorStatus colorStatus = ColorStatus::Ok;
    MeasurementAcquisition stage6{bind()};

    AcquisitionInputs bind() {
        return {this,
                [](void* ctx, uint8_t count, models::ColorReading& out) {
                    auto& self = *static_cast<SharedSession*>(ctx);
                    TEST_ASSERT_EQUAL_UINT8(10, count);
                    ++self.colorCalls;
                    test_clock::advance(self.colorDelayUs);
                    out = {200, 300, 400, 100, self.colorStatus == ColorStatus::Ok, millis()};
                    return self.colorStatus;
                },
                [](void* ctx, const calibration::SizeCalibration& profile, models::SizeReading& out) {
                    auto& self = *static_cast<SharedSession*>(ctx);
                    ++self.batchCalls;
                    test_clock::extraDelayUs = self.schedulerDelayUs;
                    const auto status = self.fixture.sensor.readSize(profile, out);
                    test_clock::extraDelayUs = 0;
                    test_clock::advance(self.returnDelayUs);
                    return status;
                },
                [](void*) { return millis(); }};
    }

    std::optional<AcquisitionResult> acquire(const AcquisitionProfile& profile) {
        // Adapter for integration verification. Stage 10 owns production wiring.
        if (!presence.matchesProfile({profile.profileId, profile.origin}, profile.size)) {
            return std::nullopt;
        }
        presence.invalidateEvidence(millis());
        return stage6.acquire(profile);
    }
};

AcquisitionProfile syntheticAcquisition() {
    const auto atime = config::HardwareConfig::kTcs34725NominalAtime;
    const auto gain = config::HardwareConfig::kTcs34725NominalGainX;
    return {kProfile.provenance.profileId, kProfile.provenance.origin,
            {{0, 0, 0, 0, true, 0}, atime, gain},
            {{500, 500, 500, 500, true, 0}, atime, gain}, kProfile.chamber};
}

void test_stage6_handoffs_success_fail_timeout_and_late() {
    enum class Mode { Ok, ColorFault, BatchTimeout, BeforeSizeDeadline, DuringBatchDelay, AfterBatchLate };
    for (const auto mode : {Mode::Ok, Mode::ColorFault, Mode::BatchTimeout, Mode::BeforeSizeDeadline,
                            Mode::DuringBatchDelay, Mode::AfterBatchLate}) {
        test_gpio::state = {};
        test_clock::nowUs = uint64_t{UINT32_MAX} * 1000 - 200000;
        SharedSession session;
        session.fixture.start();
        const auto profile = syntheticAcquisition();
        auto other = profile;
        other.size.dMaxMm += 1;
        TEST_ASSERT_FALSE(session.acquire(other));
        TEST_ASSERT_EQUAL_UINT(0, session.colorCalls);
        TEST_ASSERT_EQUAL_UINT(0, session.batchCalls);
        TEST_ASSERT_TRUE(test_gpio::state.calls.empty());

        PresenceSample saved{};
        for (unsigned sample = 0; sample < 3; ++sample) {
            saved = session.fixture.pollAfter(61000);
            const auto update = session.presence.observe(saved, millis());
            TEST_ASSERT_EQUAL(sample == 2, update.event.has_value());
        }
        unsigned batchPings = 0;
        unsigned batchCalls = 0;
        auto expected = AcquisitionStatus::DeadlineExceeded;
        switch (mode) {
            case Mode::Ok:
                batchPings = 5;
                batchCalls = 1;
                expected = AcquisitionStatus::Ok;
                queuePings(5);
                break;
            case Mode::ColorFault:
                session.colorDelayUs = 0;
                session.colorStatus = ColorStatus::ReadFailed;
                expected = AcquisitionStatus::ColorReadFailed;
                break;
            case Mode::BatchTimeout:
                batchPings = 2;
                batchCalls = 1;
                expected = AcquisitionStatus::SizeReadFailed;
                queuePings();
                queuePings(1, kStuckLow);
                break;
            case Mode::BeforeSizeDeadline:
                session.colorDelayUs = 2500000;
                break;
            case Mode::DuringBatchDelay:
                session.colorDelayUs = 2000000;
                session.schedulerDelayUs = 500000;
                batchCalls = 1;
                break;
            case Mode::AfterBatchLate:
                session.colorDelayUs = 2000000;
                session.returnDelayUs = 250000;
                batchCalls = 1;
                batchPings = 5;
                queuePings(5);
                break;
        }
        if (mode == Mode::ColorFault) {
            // This short attempt can return while the last Fruit is still fresh.
            // Also make an observation at cutoff pass the independent 61 ms guard.
            test_clock::advance(70000);
            TEST_ASSERT_TRUE(session.presence.view(millis()).liveEvidence);
        }
        const auto pausedAtMs = millis();
        const auto result = session.acquire(profile);
        TEST_ASSERT_FALSE(session.presence.view(millis()).liveEvidence);
        TEST_ASSERT_TRUE(result && result->error == expected);
        TEST_ASSERT_EQUAL_UINT(batchCalls, session.batchCalls);
        TEST_ASSERT_EQUAL_UINT(1, session.colorCalls);
        TEST_ASSERT_EQUAL(mode == Mode::Ok, result->measurement.complete);
        TEST_ASSERT_EQUAL(mode == Mode::Ok, result->measurement.size.valid);
        if (mode == Mode::AfterBatchLate) {
            TEST_ASSERT_TRUE(result->sizeStatus == SizeSensorError::Ok);
        }
        if (mode == Mode::Ok || mode == Mode::BatchTimeout || mode == Mode::DuringBatchDelay) {
            TEST_ASSERT_FALSE(session.fixture.sensor.tryReadPresence());
            test_clock::advance(60999);
            TEST_ASSERT_FALSE(session.fixture.sensor.tryReadPresence());
        }

        const auto now = millis();
        auto stale = saved;
        // It looks like a new ID and a valid EmptyRange, but its capture is at
        // the pause cutoff. A duplicate-ID check alone cannot protect this path.
        stale.pingId = saved.pingId + 1;
        stale.capturedAtMs = pausedAtMs;
        stale.distanceMm = 165;
        assertEcho(session.presence.observe(stale, now), Echo::Stale);
        TEST_ASSERT_FALSE(session.presence.authorizeExit(1, now));
        for (unsigned sample = 0; sample < 4; ++sample) {
            const auto reading = session.fixture.pollAfter(61000);
            TEST_ASSERT_FALSE(session.presence.observe(reading, millis()).event);
            TEST_ASSERT_EQUAL(sample >= 3, session.presence.view(millis()).liveEvidence);
        }
        TEST_ASSERT_TRUE(session.presence.authorizeExit(1, millis()));
        for (unsigned sample = 0; sample < 3; ++sample) {
            const auto reading = session.fixture.pollAfter(61000, kEmptyPulse);
            const auto update = session.presence.observe(reading, millis());
            TEST_ASSERT_EQUAL(sample == 2, update.event.has_value());
        }
        assertGpioTrace(3 + batchPings + 4 + 3);
    }
}

void test_fixed_seed_shared_sensor_stress() {
    SensorFixture fixture;
    fixture.start();
    uint32_t seed = 0x735E0007;
    unsigned pings = 0;
    models::SizeReading size{};
    for (unsigned operation = 0; operation < 1000; ++operation) {
        seed = seed * 1664525u + 1013904223u;
        switch ((seed >> 16) % 5) {
            case 0:
                queuePings(5);
                TEST_ASSERT_TRUE(fixture.sensor.readSize(kProfile.chamber, size) == SizeSensorError::Ok);
                pings += 5;
                break;
            case 1:
                queuePings(1, kStuckHigh);
                TEST_ASSERT_TRUE(fixture.sensor.readSize(kProfile.chamber, size) == SizeSensorError::EchoTimeout);
                TEST_ASSERT_FALSE(size.valid);
                ++pings;
                break;
            case 2:
                fixture.pollAfter(61000, kStuckLow, SizeSensorError::EchoTimeout);
                ++pings;
                break;
            default:
                fixture.pollAfter(61000 + (seed % 500000));
                ++pings;
                break;
        }
        TEST_ASSERT_FALSE(fixture.sensor.tryReadPresence());
        TEST_ASSERT_EQUAL_UINT(pings * 4, test_gpio::state.calls.size());
    }
    assertGpioTrace(pings);
    std::printf("ULTRASONIC_TRACE seed=0x735E0007 operations=1000 pings=%u\n", pings);
}
}  // namespace
