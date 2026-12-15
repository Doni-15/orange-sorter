#include <unity.h>

#include <limits>

#include "Fixtures.hpp"
#include "application/OrangeSorter.hpp"

using namespace cooperative_test;
using models::CalibrationOrigin;

void setUp() {}
void tearDown() {}

void test_bound_ports_replay_fifteen_unique_acquisitions_with_rollover() {
    reset();
    hardware::ColorSensor color;
    beginColor(color);
    FakeEcho echo;
    UltrasonicSampler sampler(echo.port());
    TEST_ASSERT_TRUE(sampler.begin() == SizeSensorError::Ok);
    Control control;
    auto profile = sampleProfile();
    constexpr uint32_t maximum = std::numeric_limits<uint32_t>::max();
#if defined(ORANGE_QA_LEGACY_ADAPTER)
    CooperativeAcquisition pipeline(color, sampler, &Control::read, &control);
    const auto begin = [&](const AcquisitionProfile& p) -> std::optional<uint32_t> {
        return pipeline.start(p);  // Same conversion in both accepted 018 target bindings.
    };
    const uint32_t expectedFirst = 1u;
#else
    CooperativeAcquisition pipeline(color, sampler, &Control::read, &control, CalibrationOrigin::Synthetic, maximum - 1u);
    const auto sensorPort = buildSorterSensors(sampler, pipeline);
    TEST_ASSERT_NOT_NULL(sensorPort.context);
    const auto begin = [&](const AcquisitionProfile& p) { return sensorPort.start(sensorPort.context, p); };
    const uint32_t expectedFirst = maximum - 1u;
#endif
    for (unsigned i = 0; i < 15; ++i) {
        tcs.startObservation();
        const auto attempt = begin(profile);
        TEST_ASSERT_TRUE(attempt.has_value());
        const auto result = run(pipeline);
        TEST_ASSERT_TRUE(result.error == AcquisitionError::Ok && result.measurement.complete);
        TEST_ASSERT_EQUAL_UINT32(result.measurement.sequenceId, *attempt);
        const auto expected = expectedFirst == 1u ? i + 1u : (i < 2u ? maximum - 1u + i : i - 1u);
        TEST_ASSERT_EQUAL_UINT32(expected, *attempt);
    }
    TEST_ASSERT_EQUAL_UINT(75u, echo.starts);
}

void test_busy_or_mismatched_sampler_cannot_admit_an_attempt() {
    reset();
    hardware::ColorSensor color;
    beginColor(color);
    FakeEcho echo;
    UltrasonicSampler sampler(echo.port());
    TEST_ASSERT_TRUE(sampler.begin() == SizeSensorError::Ok);
    Control control;
    CooperativeAcquisition pipeline(color, sampler, &Control::read, &control);
#if defined(ORANGE_QA_LEGACY_ADAPTER)
    const auto begin = [&](const AcquisitionProfile& p) -> std::optional<uint32_t> { return pipeline.start(p); };
#else
    const auto port = buildSorterSensors(sampler, pipeline);
    const auto begin = [&](const AcquisitionProfile& p) { return port.start(port.context, p); };
    FakeEcho otherEcho;
    UltrasonicSampler other(otherEcho.port());
    TEST_ASSERT_NULL(buildSorterSensors(other, pipeline).context);
    test_clock::advance(61000u);
    TEST_ASSERT_FALSE(port.presence(port.context).has_value());
    TEST_ASSERT_EQUAL_UINT(1u, echo.starts);
    TEST_ASSERT_FALSE(begin(sampleProfile()).has_value());
    TEST_ASSERT_TRUE(port.drainPresence(port.context));
#endif
    const auto first = begin(sampleProfile());
    TEST_ASSERT_TRUE(first.has_value());
    TEST_ASSERT_EQUAL_UINT32(1u, *first);
    TEST_ASSERT_FALSE(begin(sampleProfile()).has_value());
    TEST_ASSERT_EQUAL_UINT32(1u, pipeline.activeAttemptId().value_or(0u));
    pipeline.abandon();
    const auto second = begin(sampleProfile());
    TEST_ASSERT_TRUE(second.has_value());
    TEST_ASSERT_EQUAL_UINT32(2u, *second);
}

void test_explicit_physical_calibration_acquires_and_reports_matching_provenance() {
    reset();
    hardware::ColorSensor color;
    beginColor(color);
    FakeEcho echo;
    UltrasonicSampler sampler(echo.port());
    TEST_ASSERT_TRUE(sampler.begin() == SizeSensorError::Ok);
    Control control;
    auto physical = sampleProfile();
    physical.origin = CalibrationOrigin::Physical;
#if defined(ORANGE_QA_LEGACY_ADAPTER)
    CooperativeAcquisition pipeline(color, sampler, &Control::read, &control);
#else
    CooperativeAcquisition pipeline(color, sampler, &Control::read, &control, CalibrationOrigin::Physical);
#endif
    TEST_ASSERT_TRUE(pipeline.start(physical));
    const auto result = run(pipeline);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(AcquisitionError::Ok), static_cast<int>(result.error));
    TEST_ASSERT_TRUE(result.measurement.complete && result.measurement.provenance.origin == CalibrationOrigin::Physical);
    TEST_ASSERT_EQUAL_UINT32(41u, result.measurement.provenance.profileId);

    const unsigned wireBefore = tcs.transactions;
    const unsigned pingBefore = echo.starts;
    auto badOptics = physical;
    badOptics.white.gainX = 16;
    for (const auto& rejected : {sampleProfile(), badOptics}) {
        TEST_ASSERT_TRUE(pipeline.start(rejected));
        const auto out = run(pipeline);
        const auto expected = rejected.origin == CalibrationOrigin::Physical
            ? AcquisitionError::InvalidProfile : AcquisitionError::ProfileNotAllowed;
        TEST_ASSERT_EQUAL_INT(static_cast<int>(expected), static_cast<int>(out.error));
        TEST_ASSERT_FALSE(out.measurement.complete);
    }
    TEST_ASSERT_EQUAL_UINT(wireBefore, tcs.transactions);
    TEST_ASSERT_EQUAL_UINT(pingBefore, echo.starts);

    CooperativeAcquisition defaultFixture(color, sampler, &Control::read, &control);
    TEST_ASSERT_TRUE(defaultFixture.start(physical));
    TEST_ASSERT_TRUE(run(defaultFixture).error == AcquisitionError::ProfileNotAllowed);
    MeasurementAcquisition synchronous({
        &control,
        [](void*, uint8_t, models::ColorReading&) { return ColorSensorError::Ok; },
        [](void*, const calibration::SizeCalibration&, models::SizeReading&) { return SizeSensorError::Ok; },
        [](void*) { return millis(); }
    });
    TEST_ASSERT_TRUE(synchronous.acquire(physical).error == AcquisitionError::ProfileNotAllowed);
}

void test_physical_presence_tracker_emits_only_explicitly_authorized_provenance() {
    const auto profile = sampleProfile();
    const PresenceProfile physical{{41, CalibrationOrigin::Physical}, profile.size, 145, 185};
    const PresencePolicy policy{1u, 1u, 100u, 300u};
    FruitPresenceTracker fixture(physical, policy);
    TEST_ASSERT_FALSE(fixture.profileValid());
#if defined(ORANGE_QA_LEGACY_ADAPTER)
    FruitPresenceTracker target(physical, policy);
#else
    FruitPresenceTracker target(physical, policy, 1u, CalibrationOrigin::Physical);
#endif
    TEST_ASSERT_TRUE(target.profileValid());
    TEST_ASSERT_TRUE(target.matchesProfile(physical.provenance, physical.chamber));
    TEST_ASSERT_FALSE(target.matchesProfile({41, CalibrationOrigin::Synthetic}, physical.chamber));
    const auto occupied = target.observe({1, 61, SizeSensorError::Ok, 100.0f}, 61);
    TEST_ASSERT_TRUE(occupied.event.has_value());
    TEST_ASSERT_TRUE(occupied.event->provenance.origin == CalibrationOrigin::Physical);
    TEST_ASSERT_TRUE(target.authorizeExit(occupied.event->cycleId, 62));
    const auto exit = target.observe({2, 122, SizeSensorError::Ok, 165.0f}, 122);
    TEST_ASSERT_TRUE(exit.event && exit.event->kind == PresenceEventKind::Exit &&
                     exit.event->provenance.origin == CalibrationOrigin::Physical);
#if !defined(ORANGE_QA_LEGACY_ADAPTER)
    for (const auto forbidden : {CalibrationOrigin::Synthetic, CalibrationOrigin::Provisional,
                                CalibrationOrigin::Unspecified, static_cast<CalibrationOrigin>(255u)}) {
        auto input = physical;
        input.provenance.origin = forbidden;
        FruitPresenceTracker rejected(input, policy, 1u, CalibrationOrigin::Physical);
        TEST_ASSERT_FALSE(rejected.profileValid());
    }
    auto provisional = physical;
    provisional.provenance.origin = CalibrationOrigin::Provisional;
    FruitPresenceTracker invalidAllowedOrigin(provisional, policy, 1u, CalibrationOrigin::Provisional);
    TEST_ASSERT_FALSE(invalidAllowedOrigin.profileValid());
#endif
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_bound_ports_replay_fifteen_unique_acquisitions_with_rollover);
    RUN_TEST(test_busy_or_mismatched_sampler_cannot_admit_an_attempt);
    RUN_TEST(test_explicit_physical_calibration_acquires_and_reports_matching_provenance);
    RUN_TEST(test_physical_presence_tracker_emits_only_explicitly_authorized_provenance);
    return UNITY_END();
}
