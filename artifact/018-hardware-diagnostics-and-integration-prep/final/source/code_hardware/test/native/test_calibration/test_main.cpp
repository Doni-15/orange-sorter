#include "math_tests.hpp"
#include "TcsExposureModel.hpp"

#include <Arduino.h>

#include "hardware/SizeSensor.hpp"

using hardware::ColorSensor;
using hardware::SizeSensor;
using hardware::SizeSensorError;

namespace {
stage5_test::TcsExposureModel tcs;
using Fault = stage5_test::TcsExposureModel::Fault;
constexpr uint32_t kMinPingIdleUs = 61000;
constexpr uint8_t kTrigPin = 5;
constexpr uint8_t kEchoPin = 18;

TwoWire::Exchange exchangeWithTcs(const TwoWire::Exchange& request) {
    return tcs.exchange(request);
}

void assertSizeError(SizeSensorError expected, SizeSensorError actual) {
    TEST_ASSERT_EQUAL_INT(static_cast<int>(expected), static_cast<int>(actual));
}

void clearClock() {
    test_clock::virtualTime = true;
    test_clock::nowUs = 0;
    test_clock::waitedUs = 0;
    test_clock::uptimeMs = 0;
    test_clock::extraDelayUs = 0;
}

void assertEmptyColor(const models::ColorReading& value) {
    TEST_ASSERT_FALSE(value.valid);
    TEST_ASSERT_EQUAL_UINT16(0, value.red);
    TEST_ASSERT_EQUAL_UINT16(0, value.green);
    TEST_ASSERT_EQUAL_UINT16(0, value.blue);
    TEST_ASSERT_EQUAL_UINT16(0, value.clear);
    TEST_ASSERT_EQUAL_UINT32(0, value.capturedAtMs);
}

void assertEmptySize(const models::SizeReading& value) {
    TEST_ASSERT_FALSE(value.valid);
    TEST_ASSERT_EQUAL_FLOAT(0, value.rawDistanceMm);
    TEST_ASSERT_EQUAL_FLOAT(0, value.estimatedDiameterMm);
    TEST_ASSERT_EQUAL_UINT32(0, value.capturedAtMs);
}

void startColor(ColorSensor& sensor, uint64_t epochUs = 0) {
    clearClock();
    test_clock::nowUs = epochUs;
    tcs = {};
    Wire = {};
    Wire.peripheral = exchangeWithTcs;
    assertColorError(ColorSensorError::Ok, sensor.begin());
    test_clock::advance(60000);
    tcs.startObservation();
}

void assertFreshFrames(const models::ColorReading& output, unsigned count) {
    std::array<uint32_t, 4> valueSums{};
    uint32_t frame = 0;
    uint32_t previousFrame = 0;
    unsigned words = 0;
    uint64_t lastWordAtUs = 0;
    const uint8_t wordCommands[] = {0xB4, 0xB6, 0xB8, 0xBA};
    for (const auto read : tcs.reads) {
        if (read.command < 0xB4 || read.command > 0xBA) {
            continue;
        }
        const auto channel = words % 4;
        TEST_ASSERT_EQUAL_UINT8(wordCommands[channel], read.command);
        if (channel == 0) {
            frame = read.frame;
            TEST_ASSERT_TRUE(frame > previousFrame);
            previousFrame = frame;
        }
        TEST_ASSERT_EQUAL_UINT32(frame, read.frame);
        valueSums[channel] += 100 + channel * 100 + (tcs.constantCounts ? 0 : frame % 128);
        lastWordAtUs = read.atUs;
        ++words;
    }
    TEST_ASSERT_EQUAL_UINT(count * 4, words);
    const uint16_t channels[] = {output.clear, output.red, output.green, output.blue};
    for (unsigned i = 0; i < 4; ++i) {
        TEST_ASSERT_EQUAL_UINT16(std::lround(valueSums[i] / static_cast<double>(count)), channels[i]);
    }
    TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(lastWordAtUs / 1000), output.capturedAtMs);
    TEST_ASSERT_TRUE(output.valid && tcs.matched && Wire.matched);
}

void startSize(SizeSensor& sensor) {
    clearClock();
    test_gpio::state = {};
    assertSizeError(SizeSensorError::Ok, sensor.begin());
    test_gpio::state.calls.clear();
    test_gpio::state.useEchoScript = true;
}

void scriptEcho(uint32_t pulseUs) {
    test_gpio::state.scriptedEchoes.push_back({0, 200, pulseUs});
}

void scriptFive(uint32_t pulseUs) {
    for (unsigned i = 0; i < 5; ++i) {
        scriptEcho(pulseUs);
    }
}

unsigned assertPingTrace(uint32_t startedAtUs, unsigned expectedCount) {
    using test_gpio::Operation;
    const auto& calls = test_gpio::state.calls;
    TEST_ASSERT_EQUAL_UINT(expectedCount * 4, calls.size());
    uint32_t previousEchoEndUs = startedAtUs;
    unsigned pings = 0;
    for (unsigned i = 0; i < calls.size(); i += 4) {
        TEST_ASSERT_TRUE(calls[i].operation == Operation::Write);
        TEST_ASSERT_EQUAL_UINT8(LOW, calls[i].value);
        TEST_ASSERT_TRUE(calls[i+1].operation == Operation::Write);
        TEST_ASSERT_EQUAL_UINT8(HIGH, calls[i+1].value);
        TEST_ASSERT_TRUE(calls[i+2].operation == Operation::Write);
        TEST_ASSERT_EQUAL_UINT8(LOW, calls[i+2].value);
        for (unsigned j = 0; j < 3; ++j) {
            TEST_ASSERT_EQUAL_UINT8(kTrigPin, calls[i+j].pin);
        }
        TEST_ASSERT_EQUAL_UINT32(2, calls[i+1].atUs - calls[i].atUs);
        TEST_ASSERT_EQUAL_UINT32(10, calls[i+2].atUs - calls[i+1].atUs);
        TEST_ASSERT_TRUE(calls[i+3].operation == Operation::PulseIn);
        TEST_ASSERT_EQUAL_UINT8(kEchoPin, calls[i+3].pin);
        TEST_ASSERT_EQUAL_UINT8(HIGH, calls[i+3].value);
        TEST_ASSERT_EQUAL_UINT32(30000, calls[i+3].timeoutUs);
        TEST_ASSERT_EQUAL_UINT32(calls[i+2].atUs, calls[i+3].atUs);
        TEST_ASSERT_TRUE(calls[i].atUs - previousEchoEndUs >= kMinPingIdleUs);
        previousEchoEndUs = calls[i+3].finishedAtUs;
        ++pings;
    }
    TEST_ASSERT_FALSE(test_gpio::state.echoScriptExhausted);
    TEST_ASSERT_EQUAL_UINT8(LOW, test_gpio::state.levels[kTrigPin]);
    return pings;
}

void test_average_initialization_count_and_no_traffic_on_invalid() {
    ColorSensor sensor;
    auto output = equalCounts(123);
    assertColorError(ColorSensorError::NotInitialized, sensor.readAveraged(10, output));
    assertEmptyColor(output);
    TEST_ASSERT_TRUE(Wire.transferTimesUs.empty());
    startColor(sensor);
    for (const uint8_t invalid : {0, 11, 255}) {
        output = equalCounts(123);
        assertColorError(ColorSensorError::ReadFailed, sensor.readAveraged(invalid, output));
        assertEmptyColor(output);
        TEST_ASSERT_EQUAL_UINT(0, tcs.transactions);
    }
    assertColorError(ColorSensorError::Ok, sensor.readAveraged(1, output));
    assertFreshFrames(output, 1);
}

void test_average_reads_distinct_frames_even_with_identical_values() {
    ColorSensor sensor;
    startColor(sensor);
    models::ColorReading output{};
    const auto beganAtUs = test_clock::nowUs;
    assertColorError(ColorSensorError::Ok, sensor.readAveraged(10, output));
    assertFreshFrames(output, 10);
    TEST_ASSERT_TRUE(test_clock::nowUs - beganAtUs >= 1126400);
    TEST_ASSERT_TRUE(test_clock::nowUs - beganAtUs < 2000000);
    TEST_ASSERT_EQUAL_UINT(21, tcs.enables.size());
    for (unsigned i = 0; i < 20; i += 2) {
        TEST_ASSERT_EQUAL_UINT8(1, tcs.enables[i]);
        TEST_ASSERT_EQUAL_UINT8(3, tcs.enables[i+1]);
        TEST_ASSERT_TRUE(tcs.enableTimes[i+1] - tcs.enableTimes[i] >= 56320);
    }
    TEST_ASSERT_EQUAL_UINT8(3, tcs.enable);
    tcs.constantCounts = true;
    const auto previousFrame = tcs.frame;
    tcs.startObservation();
    assertColorError(ColorSensorError::Ok, sensor.readAveraged(10, output));
    assertFreshFrames(output, 10);
    TEST_ASSERT_TRUE(tcs.frame >= previousFrame + 10);
    TEST_ASSERT_EQUAL_UINT16(100, output.clear);
}

void test_average_high_counts_do_not_overflow_and_half_rounds_up() {
    ColorSensor sensor;
    models::ColorReading output{};
    for (const uint16_t expected : {0, 21503}) {
        startColor(sensor);
        // Inject the same valid count at the device boundary for all channels.
        tcs.constantCounts = true;
        static uint16_t value;
        value = expected;
        Wire.peripheral = [](const TwoWire::Exchange& request) {
            auto result = tcs.exchange(request);
            if (result.rx.size() == 2) {
                result.rx = {static_cast<uint8_t>(value), static_cast<uint8_t>(value >> 8)};
            }
            return result;
        };
        assertColorError(ColorSensorError::Ok, sensor.readAveraged(10, output));
        TEST_ASSERT_EQUAL_UINT16(expected, output.clear);
        TEST_ASSERT_EQUAL_UINT16(expected, output.red);
        TEST_ASSERT_EQUAL_UINT16(expected, output.green);
        TEST_ASSERT_EQUAL_UINT16(expected, output.blue);
        TEST_ASSERT_TRUE(output.valid);
    }
    startColor(sensor);
    assertColorError(ColorSensorError::Ok, sensor.readAveraged(2, output));
    assertFreshFrames(output, 2);
    TEST_ASSERT_EQUAL_UINT16(103, output.clear); // Frames 2 and 3, 102.5 counts.
}

void test_color_frame_window_rejects_early_or_crossed_exposure() {
    ColorSensor sensor;
    models::ColorReading out{};
    for (const uint32_t blueAtUs : {95289u, 95290u, 95291u, 95341u}) {
        startColor(sensor);
        tcs.firstExposureUs = 47670;
        tcs.subsequentExposureUs = 47670;
        tcs.blueCompletionUs = blueAtUs;
        // The AEN transfer advances 50 us between command start and application.
        const bool success = blueAtUs + 50 < 95340;
        assertColorError(success ? ColorSensorError::Ok : ColorSensorError::ReadFailed,
                         sensor.readAveraged(1, out));
        if (success) {
            assertFreshFrames(out, 1);
        } else {
            assertEmptyColor(out);
            if (blueAtUs == 95341) {
                TEST_ASSERT_TRUE(tcs.reads[tcs.reads.size()-2].frame >
                                 tcs.reads[tcs.reads.size()-3].frame);
            }
        }
    }
    startColor(sensor);
    tcs.firstExposureUs = 56320;
    assertColorError(ColorSensorError::Ok, sensor.readAveraged(1, out));
    assertFreshFrames(out, 1);
    startColor(sensor);
    tcs.firstExposureUs = 62000;   // A modeled late first conversion leaves AVALID low.
    out = equalCounts(7);
    assertColorError(ColorSensorError::ReadFailed, sensor.readAveraged(1, out));
    assertEmptyColor(out);
    TEST_ASSERT_EQUAL_UINT8(3, tcs.enable);
    tcs.firstExposureUs = 50400;
    tcs.startObservation();
    assertColorError(ColorSensorError::Ok, sensor.readAveraged(1, out));
}

void test_average_stale_or_missing_frames_fail_without_publication() {
    ColorSensor sensor;
    auto output = equalCounts(5);
    startColor(sensor);
    tcs.retainAvalid = true;
    assertColorError(ColorSensorError::ReadFailed, sensor.readAveraged(10, output));
    assertEmptyColor(output);
    TEST_ASSERT_EQUAL_UINT(2, tcs.enables.size());
    TEST_ASSERT_TRUE(sensor.isReady());

    for (unsigned position = 1; position <= 10; ++position) {
        for (const bool stale : {false, true}) {
            startColor(sensor);
            if (stale) {
                tcs.staleAtPosition = position;
            } else {
                tcs.missingAtPosition = position;
            }
            output = equalCounts(5);
            assertColorError(ColorSensorError::ReadFailed, sensor.readAveraged(10, output));
            assertEmptyColor(output);
            TEST_ASSERT_EQUAL_UINT(position, tcs.batchPosition);
            TEST_ASSERT_EQUAL_UINT8(3, tcs.enable);
            TEST_ASSERT_TRUE(sensor.isReady());
        }
    }

    startColor(sensor);
    assertColorError(ColorSensorError::Ok, sensor.readAveraged(10, output));
    assertFreshFrames(output, 10);
}

void test_color_failpoints_in_all_transactions_and_sample_positions() {
    ColorSensor sensor;
    models::ColorReading output{};
    // Three config reads, nine transfers per sample, and two cleanup transfers.
    const unsigned last = 3 + 9 * 10 + 2;
    for (unsigned transaction = 1; transaction <= last; ++transaction) {
        const bool isWrite = transaction == last - 1 || (transaction >= 4 && transaction < last - 1 &&
                              ((transaction - 4) % 9 == 0 || (transaction - 4) % 9 == 3));
        for (const auto fault : {Fault::Nack, Fault::Short, Fault::MissingByte}) {
            if (isWrite && fault != Fault::Nack) {
                continue;
            }
            startColor(sensor);
            tcs.fault = fault;
            tcs.faultTransaction = transaction;
            output = equalCounts(99);
            assertColorError(ColorSensorError::ReadFailed, sensor.readAveraged(10, output));
            assertEmptyColor(output);
            const unsigned cleanupTransfers = transaction > 3 && transaction < last - 1 ? 2 : 0;
            TEST_ASSERT_TRUE(tcs.transactions <= transaction + cleanupTransfers);
            TEST_ASSERT_FALSE(sensor.isReady());
            assertColorError(ColorSensorError::NotInitialized, sensor.readAveraged(1, output));
            TEST_ASSERT_TRUE(tcs.matched && Wire.matched);
        }
    }
    startColor(sensor);
    assertColorError(ColorSensorError::Ok, sensor.readAveraged(10, output));
}

void test_byte_queue_rejection_and_config_mismatch_require_reinitialization() {
    ColorSensor sensor;
    models::ColorReading output{};
    // Reject command pointer, ENABLE value, or a late read pointer.
    for (const unsigned offset : {1, 5, 12}) {
        startColor(sensor);
        Wire.rejectWriteCall = Wire.writeCalls + offset;
        assertColorError(ColorSensorError::ReadFailed, sensor.readAveraged(2, output));
        assertEmptyColor(output);
        TEST_ASSERT_FALSE(sensor.isReady());
        TEST_ASSERT_TRUE(Wire.matched);
    }
    for (const unsigned fault : {0, 1, 2, 3}) {
        startColor(sensor);
        switch (fault) {
            case 0: tcs.atime ^= 1; break;
            case 1: tcs.gain ^= 1; break;
            case 2: tcs.enable |= 8; break;
            case 3: tcs.enable = 1; break;
        }
        assertColorError(ColorSensorError::ReadFailed, sensor.readAveraged(10, output));
        assertEmptyColor(output);
        TEST_ASSERT_TRUE(tcs.enables.empty());
        TEST_ASSERT_FALSE(sensor.isReady());
    }
    startColor(sensor);
    assertColorError(ColorSensorError::Ok, sensor.readAveraged(1, output));
}

void test_each_color_channel_clips_at_each_position_before_averaging() {
    ColorSensor sensor;
    models::ColorReading output{};
    for (unsigned position = 1; position <= 10; ++position) {
        for (unsigned channel = 0; channel < 4; ++channel) {
            for (const uint16_t value : {21503, 21504, 21505}) {
                startColor(sensor);
                tcs.clipPosition = position;
                tcs.clipChannel = channel;
                tcs.clipValue = value;
                const bool clips = value >= kNominalClip;
                assertColorError(clips ? ColorSensorError::Saturated : ColorSensorError::Ok,
                                 sensor.readAveraged(10, output));
                if (clips) {
                    assertEmptyColor(output);
                    TEST_ASSERT_EQUAL_UINT(position, tcs.batchPosition);
                    TEST_ASSERT_EQUAL_UINT8(3, tcs.enable);
                    TEST_ASSERT_TRUE(sensor.isReady());
                } else {
                    TEST_ASSERT_TRUE(output.valid);
                }
            }
        }
    }
}

void test_active_atime_drives_the_actual_batch_clipping_boundary() {
    const bool alternate = config::HardwareConfig::kTcs34725NominalAtime == 0xF0;
    const uint16_t expectedLimit = alternate ? 16384 : 21504;
    ColorSensor sensor;
    models::ColorReading output{};
    for (const bool clipped : {false, true}) {
        startColor(sensor);
        TEST_ASSERT_EQUAL_UINT8(alternate ? 0xF0 : 0xEB, tcs.atime);
        tcs.firstExposureUs = alternate ? 38400 : 50400;
        tcs.subsequentExposureUs = tcs.firstExposureUs;
        tcs.clipPosition = 1;
        tcs.clipChannel = 1;
        tcs.clipValue = expectedLimit - (clipped ? 0 : 1);
        assertColorError(clipped ? ColorSensorError::Saturated : ColorSensorError::Ok,
                         sensor.readAveraged(1, output));
        if (clipped) {
            assertEmptyColor(output);
        } else {
            TEST_ASSERT_EQUAL_UINT16(expectedLimit - 1, output.red);
        }
    }
}

void test_cleanup_readback_peer_and_deadline() {
    ColorSensor sensor;
    models::ColorReading output{};
    constexpr unsigned kOneSampleCleanupRead = 3 + 9 + 2;
    startColor(sensor);
    tcs.wrongEnableReadAt = kOneSampleCleanupRead;
    assertColorError(ColorSensorError::ReadFailed, sensor.readAveraged(1, output));
    assertEmptyColor(output);
    TEST_ASSERT_FALSE(sensor.isReady());
    assertColorError(ColorSensorError::Ok, sensor.begin());
    tcs.startObservation();
    tcs.wrongEnableReadAt = 0;
    assertColorError(ColorSensorError::Ok, sensor.readAveraged(1, output));
    tcs.peerPresent = true;
    Wire.beginTransmission(0x3C);
    TEST_ASSERT_EQUAL_UINT8(0, Wire.endTransmission());
    TEST_ASSERT_TRUE(Wire.matched);
    TEST_ASSERT_EQUAL_UINT32(100000, Wire.clockHz);

    startColor(sensor);
    tcs.intraTransactionDelay = kOneSampleCleanupRead;
    tcs.additionalDelayUs = 1900000;
    assertColorError(ColorSensorError::ReadFailed, sensor.readAveraged(1, output));
    assertEmptyColor(output);
    TEST_ASSERT_TRUE(sensor.isReady());
    TEST_ASSERT_EQUAL_UINT8(3, tcs.enable);
}

void test_color_rollover_batch_deadline_and_recovery() {
    ColorSensor sensor;
    models::ColorReading output{};
    startColor(sensor);
    constexpr uint64_t millisecondRolloverUs = (uint64_t{1} << 32) * 1000;
    assertColorError(ColorSensorError::Ok, sensor.readAveraged(1, output));
    const uint64_t captureFromStartUs = tcs.reads[tcs.reads.size() - 2].atUs;
    TEST_ASSERT_TRUE(captureFromStartUs > 110000);
    startColor(sensor, millisecondRolloverUs - captureFromStartUs);
    assertColorError(ColorSensorError::Ok, sensor.readAveraged(1, output));
    TEST_ASSERT_EQUAL_UINT32(0, output.capturedAtMs);
    assertFreshFrames(output, 1);

    startColor(sensor);
    test_clock::extraDelayUs = 2000000;
    assertColorError(ColorSensorError::ReadFailed, sensor.readAveraged(10, output));
    assertEmptyColor(output);
    TEST_ASSERT_EQUAL_UINT8(3, tcs.enable);
    TEST_ASSERT_TRUE(tcs.transactions < 10);
    test_clock::extraDelayUs = 0;
    tcs.startObservation();
    assertColorError(ColorSensorError::Ok, sensor.readAveraged(1, output));
    assertFreshFrames(output, 1);
}

void test_size_requires_initialization_and_explicit_valid_profile() {
    SizeSensor sensor;
    models::SizeReading output{100, 70, true, 900};
    assertSizeError(SizeSensorError::NotInitialized, sensor.readSize(output));
    assertEmptySize(output);
    assertSizeError(SizeSensorError::NotInitialized, sensor.readSize(kSyntheticChamber, output));
    startSize(sensor);
    assertSizeError(SizeSensorError::OutOfRange, sensor.readSize(output));
    assertSizeError(SizeSensorError::OutOfRange, sensor.readSize({0, 0, 0, 0}, output));
    assertEmptySize(output);
    TEST_ASSERT_TRUE(test_gpio::state.calls.empty());
}

void test_size_median_for_all_120_permutations() {
    SizeSensor sensor;
    std::array<uint32_t, 5> echoes{480, 550, 600, 650, 1150};
    unsigned permutations = 0;
    do {
        startSize(sensor);
        for (const uint32_t echoUs : echoes) {
            scriptEcho(echoUs);
        }
        models::SizeReading out{};
        assertSizeError(SizeSensorError::Ok, sensor.readSize(kSyntheticChamber, out));
        TEST_ASSERT_TRUE(out.valid);
        TEST_ASSERT_FLOAT_WITHIN(0.001f, 102.9f, out.rawDistanceMm);
        TEST_ASSERT_FLOAT_WITHIN(0.002f, 69.88375f, out.estimatedDiameterMm);
        TEST_ASSERT_EQUAL_UINT32(millis(), out.capturedAtMs);
        assertPingTrace(0, 5);
        ++permutations;
    } while (std::next_permutation(echoes.begin(), echoes.end()));
    TEST_ASSERT_EQUAL_UINT(120, permutations);
}

void test_size_zero_through_five_outliers_and_empty_chamber() {
    SizeSensor sensor;
    for (unsigned outliers = 0; outliers <= 5; ++outliers) {
        startSize(sensor);
        for (unsigned i = 0; i < 5; ++i) {
            scriptEcho(i < outliers ? 962 : 600); // 164.983 mm or 102.9 mm.
        }
        models::SizeReading out{110, 60, true, 2};
        assertSizeError(outliers > 2 ? SizeSensorError::OutOfRange : SizeSensorError::Ok,
                        sensor.readSize(kSyntheticChamber, out));
        if (outliers > 2) {
            assertEmptySize(out);
        } else {
            TEST_ASSERT_FLOAT_WITHIN(0.001f, 102.9f, out.rawDistanceMm);
        }
        assertPingTrace(0, 5);
    }
}

void test_size_rejects_majority_outside_chamber_even_if_median_inside() {
    SizeSensor sensor;
    for (unsigned below = 0; below <= 5; ++below) {
        for (unsigned above = 0; above + below <= 5; ++above) {
            startSize(sensor);
            for (unsigned i = 0; i < below; ++i) {
                scriptEcho(400); // 68.6 mm, below the chamber window.
            }
            for (unsigned i = below + above; i < 5; ++i) {
                scriptEcho(600); // 102.9 mm, within the chamber window.
            }
            for (unsigned i = 0; i < above; ++i) {
                scriptEcho(850); // 145.775 mm, above the chamber window.
            }
            models::SizeReading output{100, 70, true, 900};
            const bool majorityInWindow = below + above <= 2;
            assertSizeError(majorityInWindow ? SizeSensorError::Ok : SizeSensorError::OutOfRange,
                            sensor.readSize(kSyntheticChamber, output));
            assertPingTrace(0, 5);
            if (majorityInWindow) {
                TEST_ASSERT_FLOAT_WITHIN(0.001f, 102.9f, output.rawDistanceMm);
                TEST_ASSERT_TRUE(output.valid);
            } else {
                assertEmptySize(output);
            }
        }
    }

    // At the nominal speed, 1000 and 2000 us give exactly 171.5 and 343 mm.
    struct Boundary {
        uint32_t echoUs;
        float distanceMm;
        bool lower;
    };
    const Boundary edges[] = {{1000, 171.5f, true}, {2000, 343.0f, false}};
    for (const auto& edge : edges) {
        calibration::SizeCalibration profile{400.0f, 35.0f, 171.5f, 343.0f};
        for (const bool includeEndpoint : {true, false}) {
            startSize(sensor);
            // The endpoint produces the median and accounts for three of the five echoes.
            for (const uint32_t echoUs : {900u, edge.echoUs, 2100u, edge.echoUs, edge.echoUs}) {
                scriptEcho(echoUs);
            }
            if (!includeEndpoint) {
                if (edge.lower) {
                    profile.dMinMm = std::nextafter(edge.distanceMm, profile.dMaxMm);
                } else {
                    profile.dMaxMm = std::nextafter(edge.distanceMm, profile.dMinMm);
                }
            }
            models::SizeReading output{100, 70, true, 900};
            assertSizeError(includeEndpoint ? SizeSensorError::Ok : SizeSensorError::OutOfRange,
                            sensor.readSize(profile, output));
            assertPingTrace(0, 5);
            if (includeEndpoint) {
                TEST_ASSERT_TRUE(output.valid);
                TEST_ASSERT_EQUAL_FLOAT(edge.distanceMm, output.rawDistanceMm);
            } else {
                assertEmptySize(output);
            }
        }
    }
}

void test_size_faults_at_every_position_and_recovery_at_safe_interval() {
    SizeSensor sensor;
    const std::array<test_gpio::Echo, 6> faults{{
        {0, std::nullopt, std::nullopt}, {std::nullopt, std::nullopt, std::nullopt},
        {0, 200, std::nullopt}, {15000, 14000, 1500}, {0, 200, 116}, {0, 200, 24000},
    }};
    for (unsigned i = 0; i < faults.size(); ++i) {
        for (unsigned position = 0; position < 5; ++position) {
            startSize(sensor);
            for (unsigned p = 0; p < position; ++p) {
                scriptEcho(600);
            }
            test_gpio::state.scriptedEchoes.push_back(faults[i]);
            scriptFive(600);
            models::SizeReading out{100, 70, true, 900};
            const auto expected = i < 4 ? SizeSensorError::EchoTimeout :
                                  i == 4 ? SizeSensorError::BelowDeadZone : SizeSensorError::OutOfRange;
            assertSizeError(expected, sensor.readSize(kSyntheticChamber, out));
            assertEmptySize(out);
            assertPingTrace(0, position + 1);
            const uint32_t endedAtUs = test_clock::waitedUs;
            test_gpio::state.calls.clear();
            assertSizeError(SizeSensorError::Ok, sensor.readSize(kSyntheticChamber, out));
            assertPingTrace(endedAtUs, 5);
        }
    }
}

void test_size_repeated_timeout_and_raw_to_batch_spacing() {
    SizeSensor sensor;
    startSize(sensor);
    models::SizeReading out{100, 70, true, 900};
    for (unsigned i = 0; i < 5; ++i) {
        test_gpio::state.calls.clear();
        test_gpio::state.scriptedEchoes.push_back({});
        const uint32_t before = test_clock::waitedUs;
        assertSizeError(SizeSensorError::EchoTimeout, sensor.readSize(kSyntheticChamber, out));
        assertPingTrace(before, 1);
        assertEmptySize(out);
    }
    scriptEcho(600);
    float raw = 0;
    test_clock::advance(kMinPingIdleUs); // The raw caller owns this interval.
    assertSizeError(SizeSensorError::Ok, sensor.readDistanceMm(raw));
    const uint32_t endedAtUs = test_clock::waitedUs;
    test_gpio::state.calls.clear();
    scriptFive(600);
    assertSizeError(SizeSensorError::Ok, sensor.readSize(kSyntheticChamber, out));
    assertPingTrace(endedAtUs, 5);
    const uint32_t batchEndUs = test_clock::waitedUs;
    test_gpio::state.calls.clear();
    scriptFive(600);
    assertSizeError(SizeSensorError::Ok, sensor.readSize(kSyntheticChamber, out));
    assertPingTrace(batchEndUs, 5);
}

void test_size_dead_zone_upper_range_deadline_and_rollover() {
    SizeSensor sensor;
    startSize(sensor);
    // 117 us -> 20.0655 mm; 23323 us -> 3999.8945 mm, 23324 us -> 4000.066 mm.
    scriptFive(117);
    models::SizeReading out{};
    assertSizeError(SizeSensorError::Ok, sensor.readSize({165, 35, 20, 30}, out));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 20.0655f, out.rawDistanceMm);
    scriptFive(23323);
    assertSizeError(SizeSensorError::Ok, sensor.readSize({5000, 35, 3900, 4000}, out));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 3999.8945f, out.rawDistanceMm);
    scriptEcho(23324);
    assertSizeError(SizeSensorError::OutOfRange, sensor.readSize({5000, 35, 3900, 4000}, out));
    assertEmptySize(out);

    startSize(sensor);
    test_clock::nowUs = (uint64_t{1} << 32) * 1000 - 10000;
    scriptFive(600);
    assertSizeError(SizeSensorError::Ok, sensor.readSize(kSyntheticChamber, out));
    assertPingTrace(0, 5);
    TEST_ASSERT_EQUAL_UINT32(millis(), out.capturedAtMs);
    TEST_ASSERT_TRUE(out.capturedAtMs < 500);

    startSize(sensor);
    test_clock::extraDelayUs = 450000;
    assertSizeError(SizeSensorError::OutOfRange, sensor.readSize(kSyntheticChamber, out));
    TEST_ASSERT_TRUE(test_gpio::state.calls.empty());
    assertEmptySize(out);
    test_clock::extraDelayUs = 340000;
    scriptEcho(600);
    assertSizeError(SizeSensorError::OutOfRange, sensor.readSize(kSyntheticChamber, out));
    assertPingTrace(0, 1); // No catch-up ping on later oversleep.
    assertEmptySize(out);
}

void test_stress_thousand_batches_with_bounded_synthetic_state() {
    ColorSensor color;
    SizeSensor size;
    startColor(color);
    startSize(size);
    // startSize resets the virtual clock, so restore a consistent color epoch.
    startColor(color);
    for (unsigned iteration = 0; iteration < 1000; ++iteration) {
        tcs.startObservation();
        Wire.transferTimesUs.clear();
        tcs.clipPosition = iteration % 2 ? 1 : 0;
        models::ColorReading rg{};
        models::SizeReading mm{};
        assertColorError(iteration % 2 ? ColorSensorError::Saturated : ColorSensorError::Ok,
                         color.readAveraged(10, rg));
        const uint32_t start = test_clock::waitedUs;
        test_gpio::state.calls.clear();
        if (iteration % 2) {
            test_gpio::state.scriptedEchoes.push_back({});
            assertSizeError(SizeSensorError::EchoTimeout, size.readSize(kSyntheticChamber, mm));
            assertEmptyColor(rg);
            assertEmptySize(mm);
        } else {
            scriptFive(600);
            assertSizeError(SizeSensorError::Ok, size.readSize(kSyntheticChamber, mm));
            TEST_ASSERT_TRUE(rg.valid && mm.valid);
        }
        TEST_ASSERT_TRUE(test_clock::waitedUs - start < 500000);
        TEST_ASSERT_TRUE(test_gpio::state.scriptedEchoes.empty());
        TEST_ASSERT_TRUE(tcs.reads.size() < 80);
    }
}
}  // namespace

void setUp() {
    clearClock();
    Wire = {};
    test_gpio::state = {};
}

void tearDown() {}

int main() {
    UNITY_BEGIN();
#ifdef ORANGE_STAGE5_TEST_ALTERNATE_ATIME
    RUN_TEST(test_active_atime_drives_the_actual_batch_clipping_boundary);
#else
    RUN_TEST(test_color_reference_endpoints_order_and_timestamp);
    RUN_TEST(test_invalid_color_reference_and_invalid_input_clear_old_results);
    RUN_TEST(test_color_minimum_span_and_zero_clear);
    RUN_TEST(test_color_calibration_translation_and_monotonicity);
    RUN_TEST(test_diameter_matches_forward_oracle_vectors);
    RUN_TEST(test_diameter_invalid_and_adjacent_boundaries);
    RUN_TEST(test_diameter_monotonicity_and_scaling_against_forward_geometry);
    RUN_TEST(test_average_initialization_count_and_no_traffic_on_invalid);
    RUN_TEST(test_average_reads_distinct_frames_even_with_identical_values);
    RUN_TEST(test_average_high_counts_do_not_overflow_and_half_rounds_up);
    RUN_TEST(test_color_frame_window_rejects_early_or_crossed_exposure);
    RUN_TEST(test_average_stale_or_missing_frames_fail_without_publication);
    RUN_TEST(test_color_failpoints_in_all_transactions_and_sample_positions);
    RUN_TEST(test_byte_queue_rejection_and_config_mismatch_require_reinitialization);
    RUN_TEST(test_each_color_channel_clips_at_each_position_before_averaging);
    RUN_TEST(test_active_atime_drives_the_actual_batch_clipping_boundary);
    RUN_TEST(test_cleanup_readback_peer_and_deadline);
    RUN_TEST(test_color_rollover_batch_deadline_and_recovery);
    RUN_TEST(test_size_requires_initialization_and_explicit_valid_profile);
    RUN_TEST(test_size_median_for_all_120_permutations);
    RUN_TEST(test_size_zero_through_five_outliers_and_empty_chamber);
    RUN_TEST(test_size_rejects_majority_outside_chamber_even_if_median_inside);
    RUN_TEST(test_size_faults_at_every_position_and_recovery_at_safe_interval);
    RUN_TEST(test_size_repeated_timeout_and_raw_to_batch_spacing);
    RUN_TEST(test_size_dead_zone_upper_range_deadline_and_rollover);
    RUN_TEST(test_stress_thousand_batches_with_bounded_synthetic_state);
#endif
    return UNITY_END();
}
