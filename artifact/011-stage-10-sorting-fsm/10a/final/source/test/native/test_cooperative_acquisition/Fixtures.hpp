#pragma once

#include <Arduino.h>
#include <Wire.h>

#include "application/CooperativeAcquisition.hpp"
#include "../test_calibration/TcsExposureModel.hpp"

namespace cooperative_test {

using namespace orange_sorter;
using namespace orange_sorter::application;
using hardware::ColorSensorError;
using hardware::SizeSensorError;

inline stage5_test::TcsExposureModel tcs;
inline TwoWire::Exchange exchange(const TwoWire::Exchange& request) {
    return tcs.exchange(request);
}

inline void reset(uint64_t atUs = 0) {
    Wire = {};
    tcs = {};
    test_clock::virtualTime = true;
    test_clock::nowUs = atUs;
    test_clock::waitedUs = 0;
    test_clock::beforeMicros = nullptr;
    Wire.peripheral = exchange;
}

inline void beginColor(hardware::ColorSensor& color) {
    TEST_ASSERT_TRUE(color.begin() == ColorSensorError::Ok);
    tcs.startObservation();
}

struct FakeEcho {
    hardware::detail::EchoCapture capture;
    bool active = false;
    bool providePulse = true;
    bool stopSucceeds = true;
        uint32_t stopDelayUs = 0;
    uint32_t token = 0;
    uint64_t epoch = 0;
    unsigned starts = 0;
    std::vector<uint64_t> triggers;

    EchoPort port() {
        return {
            this,
            [](void* context, uint32_t id, uint32_t& endedAtUs) {
                auto& self = *static_cast<FakeEcho*>(context);
                TEST_ASSERT_FALSE(self.active);
                self.active = true;
                ++self.starts;
                self.triggers.push_back(test_clock::nowUs);
                test_clock::advance(12);
                self.epoch = test_clock::nowUs;
                endedAtUs = micros();
                self.token = id;
                self.capture.begin(id, endedAtUs);
                return true;
            },
            [](void* context) -> std::optional<hardware::detail::EchoPulse> {
                auto& self = *static_cast<FakeEcho*>(context);
                TEST_ASSERT_TRUE(self.active);
                if (self.providePulse && test_clock::nowUs >= self.epoch + 800) {
                    self.capture.edge(self.token - 1, true, self.epoch + 50, self.epoch / 1000);
                    self.capture.edge(self.token, true, self.epoch + 200, self.epoch / 1000);
                    self.capture.edge(self.token, false, self.epoch + 800, (self.epoch + 800) / 1000);
                }
                return self.capture.snapshot();
            },
            [](void* context) {
                auto& self = *static_cast<FakeEcho*>(context);
                    test_clock::advance(self.stopDelayUs);
                    self.capture.cancel();
                self.active = false;
                return self.stopSucceeds;
            },
        };
    }
};

struct Control {
    MeasurementHold hold{true, true, true};
    uint64_t stopAtUs = UINT64_MAX;
    uint32_t lagBeforeControlUs = 0;

    static AcquisitionControl read(void* context) {
        auto& c = *static_cast<Control*>(context);
        if (c.lagBeforeControlUs) {
            test_clock::advance(c.lagBeforeControlUs);
            c.lagBeforeControlUs = 0;
        }
        return {c.hold, test_clock::nowUs >= c.stopAtUs};
    }
};

inline AcquisitionProfile sampleProfile() {
    const calibration::ColorReference black{{0, 0, 0, 0, true, 0}, 0xEB, 4};
    const calibration::ColorReference white{{1000, 1000, 1000, 1000, true, 0}, 0xEB, 4};
    return {41, models::CalibrationOrigin::Synthetic, black, white, {165.0f, 35.0f, 60.0f, 125.0f}};
}

inline void advanceTick(uint64_t startedUs) {
    if (test_clock::nowUs - startedUs < 4'000) {
        test_clock::advance(static_cast<uint32_t>(4'000 - (test_clock::nowUs - startedUs)));
    }
}

inline AcquisitionResult run(CooperativeAcquisition& pipeline) {
    for (unsigned i = 0; i < 750; ++i) {
        const uint64_t start = test_clock::nowUs;
        const auto result = pipeline.poll();
        if (result) {
            return *result;
        }
        advanceTick(start);
    }
    TEST_FAIL_MESSAGE("attempt did not terminate");
    return {};
}

}  // namespace cooperative_test
