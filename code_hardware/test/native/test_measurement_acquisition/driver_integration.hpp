#pragma once

#include <Arduino.h>

#include "../test_calibration/TcsExposureModel.hpp"

namespace {
stage5_test::TcsExposureModel sensorModel;

TwoWire::Exchange exchangeWithColorChip(const TwoWire::Exchange& request) {
    return sensorModel.exchange(request);
}

struct Drivers {
    hardware::ColorSensor color;
    hardware::SizeSensor size;
    unsigned colorCalls = 0;
    unsigned sizeCalls = 0;
    uint32_t sizeEnteredAtUs = 0;

    void start() {
        sensorModel = {};
        sensorModel.constantCounts = true;
        Wire = {};
        Wire.peripheral = exchangeWithColorChip;
        test_gpio::state = {};
        test_clock::virtualTime = true;
        test_clock::nowUs = 0;
        test_clock::waitedUs = 0;
        test_clock::extraDelayUs = 0;
        TEST_ASSERT_TRUE(color.begin() == ColorSensorError::Ok);
        TEST_ASSERT_TRUE(size.begin() == SizeSensorError::Ok);
        test_gpio::state.calls.clear();
        test_gpio::state.useEchoScript = true;
        sensorModel.startObservation();
    }

    AcquisitionInputs bind() {
        return {this,
                [](void* ctx, uint8_t count, models::ColorReading& reading) {
                    auto& self = *static_cast<Drivers*>(ctx);
                    ++self.colorCalls;
                    return self.color.readAveraged(count, reading);
                },
                [](void* ctx, const calibration::SizeCalibration& profile, models::SizeReading& reading) {
                    auto& self = *static_cast<Drivers*>(ctx);
                    ++self.sizeCalls;
                    self.sizeEnteredAtUs = micros();
                    return self.size.readSize(profile, reading);
                },
                [](void*) { return millis(); }};
    }
};

AcquisitionProfile integratedProfile() {
    auto profile = syntheticProfile();
    profile.black.reading = {0, 0, 0, 0, true, 0};
    profile.white.reading = {500, 500, 500, 500, true, 0};
    return profile;
}

void queueEchoes(unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
        test_gpio::state.scriptedEchoes.push_back({0, 200, 600});
    }
}

void assertPings(unsigned count, uint32_t enteredAtUs) {
    using test_gpio::Operation;
    unsigned pings = 0;
    auto previousEnd = enteredAtUs;
    const auto& calls = test_gpio::state.calls;
    TEST_ASSERT_EQUAL_UINT(count * 4, calls.size());
    for (unsigned index = 0; index < calls.size(); index += 4) {
        TEST_ASSERT_TRUE(calls[index].operation == Operation::Write);
        TEST_ASSERT_EQUAL_UINT8(5, calls[index].pin);
        TEST_ASSERT_TRUE(calls[index].atUs - previousEnd >= 61000);
        TEST_ASSERT_TRUE(calls[index + 3].operation == Operation::PulseIn);
        TEST_ASSERT_EQUAL_UINT8(18, calls[index + 3].pin);
        TEST_ASSERT_EQUAL_UINT32(30000, calls[index + 3].timeoutUs);
        previousEnd = calls[index + 3].finishedAtUs;
        ++pings;
    }
    TEST_ASSERT_EQUAL_UINT(count, pings);
    TEST_ASSERT_TRUE(test_gpio::state.scriptedEchoes.empty());
    TEST_ASSERT_FALSE(test_gpio::state.echoScriptExhausted);
    TEST_ASSERT_EQUAL_UINT8(LOW, test_gpio::state.levels[5]);
}

void test_driver_pair_acquires_ten_frames_and_five_spaced_pings() {
    Drivers drivers;
    drivers.start();
    queueEchoes(5);
    MeasurementAcquisition pipeline(drivers.bind());
    const auto result = pipeline.acquire(integratedProfile());
    assertComplete(result, 1);
    TEST_ASSERT_EQUAL_UINT(1, drivers.colorCalls);
    TEST_ASSERT_EQUAL_UINT(1, drivers.sizeCalls);
    TEST_ASSERT_EQUAL_UINT(10, sensorModel.batchPosition);
    TEST_ASSERT_TRUE(Wire.matched && sensorModel.matched);
    TEST_ASSERT_TRUE(attemptDuration(result) >= 1431 && attemptDuration(result) < 2500);
    TEST_ASSERT_EQUAL_UINT16(200, result.measurement.color.red);
    TEST_ASSERT_EQUAL_UINT16(300, result.measurement.color.green);
    TEST_ASSERT_EQUAL_UINT16(400, result.measurement.color.blue);
    TEST_ASSERT_EQUAL_UINT16(100, result.measurement.color.clear);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 102.9f, result.measurement.size.rawDistanceMm);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 57.1f, result.measurement.size.estimatedDiameterMm);
    TEST_ASSERT_TRUE(result.measurement.size.capturedAtMs >= result.measurement.color.capturedAtMs);
    assertPings(5, drivers.sizeEnteredAtUs);
    std::printf("SYNTHETIC_TIMING,nominal,%lu ms\n", static_cast<unsigned long>(attemptDuration(result)));
}

void test_driver_partial_i2c_fault_recovers_only_after_caller_reinitializes() {
    using Fault = stage5_test::TcsExposureModel::Fault;
    for (const auto fault : {Fault::Nack, Fault::Short, Fault::MissingByte}) {
        Drivers drivers;
        drivers.start();
        sensorModel.fault = fault;
        sensorModel.faultTransaction = 9;  // First RGBC word, after the model publishes AVALID.
        if (fault == Fault::Nack) {
            sensorModel.intraTransactionDelay = 9;
            sensorModel.additionalDelayUs = 50000;
        }
        MeasurementAcquisition pipeline(drivers.bind());
        const auto failed = pipeline.acquire(integratedProfile());
        assertError(AcquisitionError::ColorReadFailed, failed);
        TEST_ASSERT_TRUE(failed.colorStatus == ColorSensorError::ReadFailed);
        TEST_ASSERT_FALSE(failed.sizeStatus);
        TEST_ASSERT_EQUAL_UINT(0, drivers.sizeCalls);
        TEST_ASSERT_EQUAL_UINT8(3, sensorModel.enable);
        TEST_ASSERT_EQUAL_UINT(11, sensorModel.transactions);  // Two cleanup operations.
        assertDiscarded(failed);
        const auto uninitialized = pipeline.acquire(integratedProfile());
        TEST_ASSERT_TRUE(uninitialized.colorStatus == ColorSensorError::NotInitialized);
        TEST_ASSERT_EQUAL_UINT(11, sensorModel.transactions);
        assertDiscarded(uninitialized);

        sensorModel.fault = Fault::None;
        sensorModel.intraTransactionDelay = 0;
        TEST_ASSERT_TRUE(drivers.color.begin() == ColorSensorError::Ok);
        sensorModel.startObservation();
        queueEchoes(5);
        assertComplete(pipeline.acquire(integratedProfile()), 3);
        assertPings(5, drivers.sizeEnteredAtUs);
    }
}

void test_driver_echo_faults_and_late_cleanup_return_without_new_sensor_call() {
    const test_gpio::Echo echoFaults[] = {{}, {0, 200, std::nullopt}};
    for (const auto& echoFault : echoFaults) {
        for (const auto goodBeforeFault : {0u, 4u}) {
            Drivers drivers;
            drivers.start();
            queueEchoes(goodBeforeFault);
            test_gpio::state.scriptedEchoes.push_back(echoFault);
            MeasurementAcquisition pipeline(drivers.bind());
            const auto failed = pipeline.acquire(integratedProfile());
            assertError(AcquisitionError::SizeReadFailed, failed);
            TEST_ASSERT_TRUE(failed.sizeStatus == SizeSensorError::EchoTimeout);
            assertDiscarded(failed);
            assertPings(goodBeforeFault + 1, drivers.sizeEnteredAtUs);

            const auto previousEchoEndUs = test_gpio::state.calls.back().finishedAtUs;
            test_gpio::state.calls.clear();
            queueEchoes(5);
            assertComplete(pipeline.acquire(integratedProfile()), 2);
            assertPings(5, drivers.sizeEnteredAtUs);
            TEST_ASSERT_TRUE(test_gpio::state.calls.front().atUs - previousEchoEndUs >= 61000);
        }
    }

    Drivers drivers;
    drivers.start();
    sensorModel.intraTransactionDelay = 95;  // Final readback in the Stage 5A model.
    sensorModel.additionalDelayUs = 1800000; // Synthetic scheduling delay, outside normal I2C timeout.
    MeasurementAcquisition pipeline(drivers.bind());
    const auto expired = pipeline.acquire(integratedProfile());
    assertError(AcquisitionError::DeadlineExceeded, expired);
    TEST_ASSERT_TRUE(expired.colorStatus == ColorSensorError::ReadFailed);
    TEST_ASSERT_TRUE(attemptDuration(expired) > 2850);
    TEST_ASSERT_EQUAL_UINT(0, drivers.sizeCalls);
    TEST_ASSERT_EQUAL_UINT8(3, sensorModel.enable);
    TEST_ASSERT_TRUE(Wire.matched);
    assertDiscarded(expired);
    std::printf("SYNTHETIC_TIMING,late_cleanup,%lu ms\n", static_cast<unsigned long>(attemptDuration(expired)));
    sensorModel.intraTransactionDelay = 0;
    sensorModel.startObservation();
    queueEchoes(5);
    assertComplete(pipeline.acquire(integratedProfile()), 2);
}

void test_driver_late_cleanup_failure_preserves_reinitialization_contract() {
    Drivers drivers;
    drivers.start();
    sensorModel.fault = stage5_test::TcsExposureModel::Fault::Nack;
    sensorModel.faultTransaction = 94; // Cleanup ENABLE write.
    sensorModel.intraTransactionDelay = 94;
    sensorModel.additionalDelayUs = 1800000;
    MeasurementAcquisition pipeline(drivers.bind());
    const auto expired = pipeline.acquire(integratedProfile());
    assertError(AcquisitionError::DeadlineExceeded, expired);
    TEST_ASSERT_TRUE(expired.colorStatus == ColorSensorError::ReadFailed);
    TEST_ASSERT_FALSE(expired.sizeStatus);
    TEST_ASSERT_TRUE(attemptDuration(expired) > 2850);
    assertDiscarded(expired);
    TEST_ASSERT_EQUAL_UINT(0, drivers.sizeCalls);

    const auto rejected = pipeline.acquire(integratedProfile());
    TEST_ASSERT_TRUE(rejected.colorStatus == ColorSensorError::NotInitialized);
    assertError(AcquisitionError::ColorReadFailed, rejected);
    assertDiscarded(rejected);
    TEST_ASSERT_EQUAL_UINT(94, sensorModel.transactions);

    sensorModel.fault = stage5_test::TcsExposureModel::Fault::None;
    sensorModel.intraTransactionDelay = 0;
    TEST_ASSERT_TRUE(drivers.color.begin() == ColorSensorError::Ok);
    sensorModel.startObservation();
    queueEchoes(5);
    assertComplete(pipeline.acquire(integratedProfile()), 3);
}
}  // namespace
