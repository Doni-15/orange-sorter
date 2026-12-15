#pragma once

#include "Fixtures.hpp"

namespace cooperative_test {

inline std::optional<ColorSensorError> oneColorStep(hardware::ColorSensor& color, models::ColorReading& out) {
    const auto transactions = tcs.transactions;
    const auto result = color.pollAveraged(out);
    TEST_ASSERT_TRUE(tcs.transactions - transactions <= 1u);
    if (tcs.transactions == transactions) {
        TEST_ASSERT_FALSE(color.lastWireStep().has_value());
    } else {
        TEST_ASSERT_TRUE(color.lastWireStep().has_value());
    }
    if (!result || *result != ColorSensorError::Ok) {
        TEST_ASSERT_FALSE(out.valid);
    }
    return result;
}

inline ColorSensorError finishColor(hardware::ColorSensor& color, models::ColorReading& out) {
    for (unsigned i = 0; i < 550; ++i) {
        const auto tick = test_clock::nowUs;
        if (const auto result = oneColorStep(color, out)) {
            return *result;
        }
        advanceTick(tick);
    }
    TEST_FAIL_MESSAGE("color did not terminate");
    return ColorSensorError::ReadFailed;
}

inline void test_ten_distinct_exposures_and_single_transaction_slots() {
    reset(UINT32_MAX - 50'000ull);
    hardware::ColorSensor color;
    beginColor(color);
    tcs.constantCounts = true;
    TEST_ASSERT_TRUE(color.startAveraged(10) == ColorSensorError::Ok);
    models::ColorReading out{};
    TEST_ASSERT_TRUE(color.readRaw(out) == ColorSensorError::ReadFailed);
    TEST_ASSERT_TRUE(finishColor(color, out) == ColorSensorError::Ok);
    TEST_ASSERT_TRUE(out.valid);
    TEST_ASSERT_EQUAL_UINT16(100, out.clear);
    TEST_ASSERT_EQUAL_UINT16(200, out.red);
    TEST_ASSERT_EQUAL_UINT16(300, out.green);
    TEST_ASSERT_EQUAL_UINT16(400, out.blue);
    TEST_ASSERT_EQUAL_UINT(95, tcs.transactions);
    std::array<uint32_t, 10> frames{};
    std::size_t words = 0;
    for (const auto& read : tcs.reads) {
        if (read.command >= 0xB4) {
            TEST_ASSERT_TRUE(words < 40);
            auto& frame = frames[words / 4];
            if (words % 4 == 0) {
                frame = read.frame;
                if (words != 0) {
                    TEST_ASSERT_GREATER_THAN_UINT32(frames[words / 4 - 1], frame);
                }
            }
            TEST_ASSERT_EQUAL_UINT32(frame, read.frame);
            ++words;
        }
    }
    TEST_ASSERT_EQUAL_UINT(40, words);
    TEST_ASSERT_TRUE(tcs.matched && Wire.matched);
}

inline void test_color_exposure_edges_reject_stale_or_late_words() {
    for (const uint32_t endUs : {95'339u, 95'340u, 95'341u}) {
        reset();
        hardware::ColorSensor color;
        beginColor(color);
        TEST_ASSERT_TRUE(color.startAveraged(1) == ColorSensorError::Ok);
        models::ColorReading out{};
        while (tcs.transactions < 7) {
            TEST_ASSERT_FALSE(oneColorStep(color, out).has_value());
            test_clock::advance(tcs.transactions < 5 ? 56'320 : 1);
        }
        const uint64_t enableDone = tcs.enableTimes.back();
        test_clock::nowUs = enableDone + 56'319;
        TEST_ASSERT_FALSE(oneColorStep(color, out).has_value());
        TEST_ASSERT_EQUAL_UINT(7, tcs.transactions);
        test_clock::advance(1);
        TEST_ASSERT_FALSE(oneColorStep(color, out).has_value());
        TEST_ASSERT_EQUAL_UINT(8, tcs.transactions);
        for (unsigned i = 0; i < 3; ++i) {
            TEST_ASSERT_FALSE(oneColorStep(color, out).has_value());
        }
        // Independent register-model transfer time, measured from before AEN on.
        test_clock::nowUs = enableDone - 50 + endUs - 50;
        TEST_ASSERT_FALSE(oneColorStep(color, out).has_value());
        const auto result = finishColor(color, out);
        TEST_ASSERT_TRUE(result == (endUs < 95'340 ? ColorSensorError::Ok : ColorSensorError::ReadFailed));
        TEST_ASSERT_EQUAL(endUs < 95'340, out.valid);
        TEST_ASSERT_EQUAL_UINT8(3, tcs.enable);
    }

    for (const bool stale : {false, true}) {
        reset();
        hardware::ColorSensor color;
        beginColor(color);
        if (stale) {
            tcs.retainAvalid = true;
            test_clock::advance(60'000);
        } else {
            tcs.missingAtPosition = 1;
        }
        tcs.clipPosition = 0;
        TEST_ASSERT_TRUE(color.startAveraged(10) == ColorSensorError::Ok);
        models::ColorReading out{};
        TEST_ASSERT_TRUE(finishColor(color, out) == ColorSensorError::ReadFailed);
        TEST_ASSERT_FALSE(out.valid);
    }
}

inline void test_color_cancel_restore_or_mark_unready() {
    for (const bool failedRestore : {false, true}) {
        reset();
        hardware::ColorSensor color;
        beginColor(color);
        TEST_ASSERT_TRUE(color.startAveraged(10) == ColorSensorError::Ok);
        models::ColorReading out{};
        for (unsigned i = 0; i < 4; ++i) {
            TEST_ASSERT_FALSE(oneColorStep(color, out).has_value());
        }
        TEST_ASSERT_EQUAL_UINT8(1, tcs.enable);
        color.cancelAveraged();
        if (failedRestore) {
            tcs.wrongEnableReadAt = 6;
        }
        TEST_ASSERT_TRUE(finishColor(color, out) == ColorSensorError::ReadFailed);
        TEST_ASSERT_FALSE(out.valid);
        TEST_ASSERT_EQUAL_UINT8(3, tcs.enable);
        TEST_ASSERT_EQUAL(!failedRestore, color.isReady());
    }
}

}  // namespace cooperative_test
