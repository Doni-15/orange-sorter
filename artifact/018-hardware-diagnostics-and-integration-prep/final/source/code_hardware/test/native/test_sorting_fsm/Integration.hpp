#pragma once

#include "Fixture.hpp"
#include "../test_calibration/TcsExposureModel.hpp"
#include "../test_classification/Fixtures.hpp"
#include "application/CooperativeAcquisition.hpp"
#include "hardware/detail/UltrasonicReading.hpp"

namespace fsm_test {

inline stage5_test::TcsExposureModel opticalModel;
inline TwoWire::Exchange simulatedOptics(const TwoWire::Exchange& request) {
    return opticalModel.exchange(request);
}

struct CapturedFixtureEcho {
    hardware::detail::EchoCapture latch;
    bool fruit = false;
    bool active = false;
    uint32_t currentId = 0;
    uint32_t lastDrainUs = 0;
    uint64_t triggerEnd = 0;
    uint32_t pulseWidthUs = 0;
    unsigned captures = 0;

    EchoPort port() {
        return {
            this,
            [](void* context, uint32_t id, uint32_t& triggerEndUs) {
                auto& echo = *static_cast<CapturedFixtureEcho*>(context);
                TEST_ASSERT_FALSE(echo.active);
                TEST_ASSERT_TRUE(micros() - echo.lastDrainUs >= 61'000);
                hardware::detail::triggerPing();
                echo.triggerEnd = test_clock::nowUs;
                triggerEndUs = micros();
                echo.latch.begin(id, triggerEndUs);
                echo.currentId = id;
                echo.pulseWidthUs = echo.fruit ? 600 : 962;
                echo.active = true;
                ++echo.captures;
                return true;
            },
            [](void* context) -> std::optional<hardware::detail::EchoPulse> {
                auto& echo = *static_cast<CapturedFixtureEcho*>(context);
                TEST_ASSERT_TRUE(echo.active);
                const uint64_t rise = echo.triggerEnd + 100;
                const uint64_t fall = rise + echo.pulseWidthUs;
                if (test_clock::nowUs >= fall && !echo.latch.snapshot()) {
                    echo.latch.edge(echo.currentId, true, rise, rise / 1000);
                    echo.latch.edge(echo.currentId, false, fall, fall / 1000);
                }
                return echo.latch.snapshot();
            },
            [](void* context) {
                auto& echo = *static_cast<CapturedFixtureEcho*>(context);
                echo.lastDrainUs = micros();
                echo.latch.cancel();
                echo.active = false;
                return true;
            }
        };
    }
};

struct NativePipeline {
    static constexpr const auto& calibration = stage8_test::kCalibration;
    AcquisitionProfile profile{calibration.provenance.profileId, calibration.provenance.origin,
                               calibration.black, calibration.white, calibration.chamber};
    FruitPresenceTracker tracker{{calibration.provenance, calibration.chamber, 159, 170}, {2, 2, 100, 200}};
    CapturedFixtureEcho echo;
    hardware::GateActuator gate;
    hardware::SortingActuator guide;
    hardware::ColorSensor color;
    UltrasonicSampler size{echo.port()};
    CooperativeAcquisition acquisition{color, size, [](void* context) {
        const auto& fixture = *static_cast<NativePipeline*>(context);
        return AcquisitionControl{fixture.sorter.measurementHold(), fixture.sorter.measurementStopRequested()};
    }, this};
    classification::RuleBaselineClassifier classifier{stage8_test::kRules};
    SorterPermission permission{true, false, false, true, true, true};
    OrangeSorter sorter{{ports(), tracker, gate, guide, classifier, profile, kPolicy,
        [](void* ctx) { return static_cast<NativePipeline*>(ctx)->permission; }, this}};

    SorterSensors ports() {
        return {
            this,
            [](void* ctx) { return static_cast<NativePipeline*>(ctx)->size.pollCapturedPresence(); },
            [](void* ctx) {
                auto& sizeOwner = static_cast<NativePipeline*>(ctx)->size;
                return sizeOwner.captureReady() && sizeOwner.cancelCapture();
            },
            [](void* ctx, const AcquisitionProfile& config) -> std::optional<uint32_t> {
                auto& f = *static_cast<NativePipeline*>(ctx);
                if (f.acquisition.start(config)) return f.acquisition.activeAttemptId();
                return std::nullopt;
            },
            [](void* ctx) { return static_cast<NativePipeline*>(ctx)->acquisition.poll(); },
            [](void* ctx) { return static_cast<NativePipeline*>(ctx)->acquisition.active(); },
            [](void* ctx) { return static_cast<NativePipeline*>(ctx)->acquisition.inColorPhase(); },
            [](void* ctx) { static_cast<NativePipeline*>(ctx)->acquisition.abandon(); },
        };
    }
};

inline void integrated_real_acquisition_tracker_rule_and_stage4_drivers() {
    for (const bool failSensor : {false, true}) {
        test_clock::virtualTime = true;
        test_clock::nowUs = 0;
        test_clock::waitedUs = 0;
        test_servo::reset();
        opticalModel = {};
        Wire = {};
        Wire.peripheral = simulatedOptics;
        NativePipeline f;
        TEST_ASSERT_TRUE(f.color.begin() == ColorSensorError::Ok);
        TEST_ASSERT_TRUE(f.size.begin() == SizeSensorError::Ok);
        opticalModel.startObservation();
        opticalModel.constantCounts = true;
        if (failSensor) {
            opticalModel.faultTransaction = 9;
            opticalModel.fault = stage5_test::TcsExposureModel::Fault::Nack;
        }
        TEST_ASSERT_TRUE(f.sorter.begin());
        std::optional<CycleOutcome> outcome;
        for (unsigned i = 0; i < 2'200 && !outcome; ++i) {
            if (f.sorter.state() == SystemState::Idle) f.echo.fruit = true;
            if (f.sorter.state() == SystemState::ReleasingFruit) f.echo.fruit = false;
            const auto start = test_clock::nowUs;
            const auto count = test_servo::writes.size();
            f.sorter.tick(millis());
            const auto writes = test_servo::writes.size() - count;
            TEST_ASSERT_TRUE(writes <= 1);
            if (writes == 1 && test_servo::writes.back().pin == kGuidePin) {
                TEST_ASSERT_EQUAL_INT(500, test_servo::pulseOn(kGatePin));
            }
            outcome = f.sorter.takeOutcome();
            const auto elapsed = test_clock::nowUs - start;
            if (elapsed < 4'000) test_clock::advance(4'000 - elapsed);
        }
        TEST_ASSERT_TRUE(outcome.has_value());
        TEST_ASSERT_FALSE(f.echo.active);
        TEST_ASSERT_FALSE(f.acquisition.active());
        if (failSensor) {
            TEST_ASSERT_TRUE(outcome->disposition == CycleDisposition::Fault && !outcome->openAccepted);
            TEST_ASSERT_EQUAL_INT(500, test_servo::pulseOn(kGatePin));
        } else {
            TEST_ASSERT_TRUE(outcome->disposition == CycleDisposition::Success);
            TEST_ASSERT_TRUE(outcome->chamberExit);
            TEST_ASSERT_TRUE(outcome->route->targetBin == TargetBin::W1_Mentah);
            TEST_ASSERT_TRUE(outcome->labels->size == SizeCategory::Sedang);
            TEST_ASSERT_EQUAL_UINT16(200, outcome->measurement->color.red);
            TEST_ASSERT_FLOAT_WITHIN(0.02f, 62.1f, outcome->measurement->size.estimatedDiameterMm);
            TEST_ASSERT_EQUAL_UINT(95, opticalModel.transactions);
        }
        TEST_ASSERT_TRUE(opticalModel.matched && Wire.matched);
    }
}

inline void integrated_fault_drain_and_abandon_with_real_cooperative_acquisition() {
    // Test 1: Stop during real TCS34725 color exposure drains Wire restore cleanly in Fault state, then recovers.
    // Test 2: HardwareFault during real TCS34725 exposure abandons WITHOUT any Wire transaction in Fault state,
    // marks color unready until color.begin(), and then recovers cleanly.
    for (const bool hardwareFault : {false, true}) {
        test_clock::virtualTime = true;
        test_clock::nowUs = 0;
        test_clock::waitedUs = 0;
        test_servo::reset();
        opticalModel = {};
        Wire = {};
        Wire.peripheral = simulatedOptics;
        NativePipeline f;
        TEST_ASSERT_TRUE(f.color.begin() == ColorSensorError::Ok);
        TEST_ASSERT_TRUE(f.size.begin() == SizeSensorError::Ok);
        opticalModel.startObservation();
        opticalModel.constantCounts = true;
        TEST_ASSERT_TRUE(f.sorter.begin());

        // Boot to Idle, admit a fruit, and advance into active TCS34725 color phase (dirty_ == true after Disable).
        for (unsigned i = 0; i < 600 && f.sorter.state() != SystemState::Idle; ++i) {
            f.sorter.tick(millis());
            test_clock::advance(4'000);
        }
        TEST_ASSERT_TRUE(f.sorter.state() == SystemState::Idle);
        f.echo.fruit = true;
        for (unsigned i = 0; i < 600 && (f.sorter.state() != SystemState::Measuring || opticalModel.transactions < 5); ++i) {
            f.sorter.tick(millis());
            test_clock::advance(4'000);
        }
        TEST_ASSERT_TRUE(f.sorter.state() == SystemState::Measuring);
        TEST_ASSERT_TRUE(f.acquisition.active() && f.acquisition.inColorPhase());

        if (hardwareFault) {
            f.permission.hardwareFault = true;
        } else {
            f.permission.stop = true;
        }
        f.sorter.tick(millis());
        test_clock::advance(4'000);
        TEST_ASSERT_TRUE(f.sorter.state() == SystemState::Fault);
        TEST_ASSERT_TRUE(f.acquisition.active());

        const unsigned wireBeforeFaultDrain = opticalModel.transactions;
        for (unsigned i = 0; i < 10 && f.acquisition.active(); ++i) {
            f.sorter.tick(millis());
            test_clock::advance(4'000);
        }
        TEST_ASSERT_FALSE(f.acquisition.active());
        TEST_ASSERT_TRUE(f.size.idle());

        if (hardwareFault) {
            // Option A: No Wire transaction allowed in Fault drain when allowsWire() is false!
            TEST_ASSERT_EQUAL_UINT(wireBeforeFaultDrain, opticalModel.transactions);
            TEST_ASSERT_FALSE(f.color.isReady());
            TEST_ASSERT_TRUE(f.color.begin() == ColorSensorError::Ok);
        } else {
            // Stop with valid holding performs bounded Wire restore and leaves color ready.
            TEST_ASSERT_TRUE(opticalModel.transactions > wireBeforeFaultDrain);
            TEST_ASSERT_TRUE(f.color.isReady());
        }

        const auto failed = f.sorter.takeOutcome();
        TEST_ASSERT_TRUE(failed && failed->disposition == CycleDisposition::Fault && !failed->openAccepted);
        TEST_ASSERT_TRUE(failed->reason == (hardwareFault ? CycleReason::Actuator : CycleReason::Stop));

        // Explicit recovery to Idle and full clean sorting cycle afterward.
        f.permission.stop = false;
        f.permission.hardwareFault = false;
        f.echo.fruit = false;
        TEST_ASSERT_TRUE(f.sorter.begin());
        std::optional<CycleOutcome> recovered;
        for (unsigned i = 0; i < 2'200 && !recovered; ++i) {
            if (f.sorter.state() == SystemState::Idle) f.echo.fruit = true;
            if (f.sorter.state() == SystemState::ReleasingFruit) f.echo.fruit = false;
            f.sorter.tick(millis());
            recovered = f.sorter.takeOutcome();
            test_clock::advance(4'000);
        }
        TEST_ASSERT_TRUE(recovered && recovered->disposition == CycleDisposition::Success &&
                         recovered->route->targetBin == TargetBin::W1_Mentah);
    }
}

}  // namespace fsm_test
