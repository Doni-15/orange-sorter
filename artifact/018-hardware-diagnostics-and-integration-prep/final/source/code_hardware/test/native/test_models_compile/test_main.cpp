#include <unity.h>

#include <cstdint>

#include "application/OrangeSorter.hpp"
#include "classification/Classifier.hpp"
#include "cloud/CloudClient.hpp"
#include "config/BlynkConfig.hpp"
#include "config/HardwareConfig.hpp"
#include "config/Pins.hpp"
#include "config/SystemConfig.hpp"
#include "hardware/ColorSensor.hpp"
#include "hardware/Display.hpp"
#include "hardware/GateActuator.hpp"
#include "hardware/SizeSensor.hpp"
#include "hardware/SortingActuator.hpp"
#include "models/ClassificationResult.hpp"
#include "models/ColorReading.hpp"
#include "models/FruitMeasurement.hpp"
#include "models/SizeReading.hpp"
#include "models/SortingRecord.hpp"
#include "utils/Logger.hpp"

using namespace orange_sorter::config;
using namespace orange_sorter::models;

void setUp(void) {}
void tearDown(void) {}

void test_gpio_uniqueness_and_safety(void) {
    const uint8_t pins[] = {
        Pins::kI2cSda,
        Pins::kI2cScl,
        Pins::kUltrasonicTrig,
        Pins::kUltrasonicEcho,
        Pins::kServoGateS1Pwm,
        Pins::kServoGuideS2Pwm,
    };
    TEST_ASSERT_EQUAL_UINT8(21, Pins::kI2cSda);
    TEST_ASSERT_EQUAL_UINT8(22, Pins::kI2cScl);
    TEST_ASSERT_EQUAL_UINT8(5, Pins::kUltrasonicTrig);
    TEST_ASSERT_EQUAL_UINT8(18, Pins::kUltrasonicEcho);
    TEST_ASSERT_EQUAL_UINT8(23, Pins::kServoGateS1Pwm);
    TEST_ASSERT_EQUAL_UINT8(19, Pins::kServoGuideS2Pwm);

    for (size_t i = 0; i < sizeof(pins); ++i) {
        // Avoid critical boot pins (0, 2, 12, 15) and SPI flash pins (6..11)
        TEST_ASSERT_NOT_EQUAL(0, pins[i]);
        TEST_ASSERT_NOT_EQUAL(2, pins[i]);
        TEST_ASSERT_NOT_EQUAL(12, pins[i]);
        TEST_ASSERT_NOT_EQUAL(15, pins[i]);
        TEST_ASSERT_TRUE(pins[i] < 6 || pins[i] > 11);
        for (size_t j = i + 1; j < sizeof(pins); ++j) {
            TEST_ASSERT_NOT_EQUAL(pins[i], pins[j]);
        }
    }
}

void test_i2c_and_ec01_geometry_baseline(void) {
    TEST_ASSERT_NOT_EQUAL(HardwareConfig::kTcs34725I2cAddress, HardwareConfig::kOledI2cAddress);
    TEST_ASSERT_EQUAL_HEX8(0x29, HardwareConfig::kTcs34725I2cAddress);
    TEST_ASSERT_EQUAL_HEX8(0x3C, HardwareConfig::kOledI2cAddress);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 35.0f, HardwareConfig::kHcSr04AngleFromRampNormalDeg);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 165.0f, HardwareConfig::kHcSr04BaselineDistanceMm);
}

void test_unified_blynk_contract_v0_to_v14(void) {
    TEST_ASSERT_EQUAL_UINT8(0, BlynkPins::kRed);
    TEST_ASSERT_EQUAL_UINT8(1, BlynkPins::kDiameterCm);
    TEST_ASSERT_EQUAL_UINT8(2, BlynkPins::kMaturityCategoryId);
    TEST_ASSERT_EQUAL_UINT8(3, BlynkPins::kMatangCounter);
    TEST_ASSERT_EQUAL_UINT8(4, BlynkPins::kAutoMode);
    TEST_ASSERT_EQUAL_UINT8(5, BlynkPins::kGreen);
    TEST_ASSERT_EQUAL_UINT8(6, BlynkPins::kBlue);
    TEST_ASSERT_EQUAL_UINT8(7, BlynkPins::kSystemStatus);
    TEST_ASSERT_EQUAL_UINT8(8, BlynkPins::kMentahCounter);
    TEST_ASSERT_EQUAL_UINT8(9, BlynkPins::kSetengahMatangCounter);
    TEST_ASSERT_EQUAL_UINT8(10, BlynkPins::kServoStatus);
    TEST_ASSERT_EQUAL_UINT8(11, BlynkPins::kEventLog);
    TEST_ASSERT_EQUAL_UINT8(12, BlynkPins::kSizeCategory);
    TEST_ASSERT_EQUAL_UINT8(13, BlynkPins::kBusinessGrade);
    TEST_ASSERT_EQUAL_UINT8(14, BlynkPins::kSystemReadyIndicator);
}

void test_data_model_safe_defaults(void) {
    ColorReading color{};
    TEST_ASSERT_FALSE(color.valid);
    TEST_ASSERT_EQUAL_UINT(2, sizeof(color.red));
    TEST_ASSERT_EQUAL_UINT(2, sizeof(color.clear));

    SizeReading size{};
    TEST_ASSERT_FALSE(size.valid);

    ClassificationResult result{};
    TEST_ASSERT_FALSE(result.valid);
    TEST_ASSERT_EQUAL_INT8(-1, static_cast<int8_t>(result.maturity));
    TEST_ASSERT_EQUAL_INT8(-1, static_cast<int8_t>(result.size));
    TEST_ASSERT_EQUAL_INT8(-1, static_cast<int8_t>(result.targetBin));
    TEST_ASSERT_EQUAL_INT8(-1, static_cast<int8_t>(result.businessGrade));
    TEST_ASSERT_EQUAL_INT8(0, static_cast<int8_t>(MaturityCategory::Mentah));
    TEST_ASSERT_EQUAL_INT8(1, static_cast<int8_t>(MaturityCategory::SetengahMatang));
    TEST_ASSERT_EQUAL_INT8(2, static_cast<int8_t>(MaturityCategory::Matang));

    SortingRecord record{};
    TEST_ASSERT_FALSE(record.gateReleased);
    TEST_ASSERT_FALSE(record.syncedToCloud);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_gpio_uniqueness_and_safety);
    RUN_TEST(test_i2c_and_ec01_geometry_baseline);
    RUN_TEST(test_unified_blynk_contract_v0_to_v14);
    RUN_TEST(test_data_model_safe_defaults);
    return UNITY_END();
}
