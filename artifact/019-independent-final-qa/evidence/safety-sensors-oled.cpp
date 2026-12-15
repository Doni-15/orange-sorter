#include <Arduino.h>
#include <Wire.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "application/ProductionApplication.hpp"
#include "application/SortingOutcomePipeline.hpp"
#include "classification/SortingDecision.hpp"
#include "config/Pins.hpp"
#include "config/SystemConfig.hpp"

using namespace orange_sorter;
using namespace application;
using namespace calibration;
using namespace classification;
using namespace hardware;
using namespace models;

unsigned failures = 0;
void expect(bool matches, const char* detail) {
    std::printf("%s %s\n", matches ? "PASS" : "FAIL", detail);
    if (!matches) { ++failures; }
}

struct Device {
    uint8_t enable = 0, atime = 0, gain = 0;
    uint32_t enabledAt = 0;
    unsigned cycle = 0;
    unsigned completedFrames = 0, conversionWriteCount = 0;
    bool wrongId = false, clippedRed = false;
    unsigned oledAddr = 0, oledData = 0;
    bool failNextOled = false;
    uint16_t addrTimeout = 0, dataTimeout = 0;
    static Device* current;

    void reset() {
        *this = {};
        current = this;
        Wire = {};
        Wire.peripheral = &handle;
        test_clock::virtualTime = true;
        test_clock::nowUs = 0;
        test_clock::waitedUs = 0;
    }

    static TwoWire::Exchange handle(const TwoWire::Exchange& req) {
        auto& d = *current;
        auto answer = req;
        if (req.address == 0x3C) {
            if (!req.tx.empty() && req.tx.front() == 0x00) {
                ++d.oledAddr;
                d.addrTimeout = Wire.getTimeOut();
            }
            if (!req.tx.empty() && req.tx.front() == 0x40) {
                ++d.oledData;
                d.dataTimeout = Wire.getTimeOut();
            }
            if (d.failNextOled) {
                answer.status = 2;
                d.failNextOled = false;
            }
            return answer;
        }
        if (req.address != 0x29 || req.tx.empty()) { return answer; }
        test_clock::advance(420);
        const uint8_t reg = req.tx.front() & 0x1Fu;
        if (req.tx.size() == 2) {
            switch (reg) {
                case 0:
                    d.enable = req.tx[1];
                    if ((d.enable & 2u) != 0) {
                        d.enabledAt = micros();
                        ++d.cycle;
                        ++d.conversionWriteCount;
                    }
                    break;
                case 1: d.atime = req.tx[1]; break;
                case 0x0F: d.gain = req.tx[1]; break;
                default: break;
            }
            return answer;
        }
        if (req.requestedBytes == 1) {
            uint8_t readout = 0;
            switch (reg) {
                case 0: readout = d.enable; break;
                case 1: readout = d.atime; break;
                case 0x0F: readout = d.gain; break;
                case 0x12: readout = d.wrongId ? 0x00 : 0x44; break;
                case 0x13: readout = (d.enable & 2u) && micros() - d.enabledAt >= 50'400u ? 1 : 0; break;
                default: break;
            }
            answer.rx.push_back(readout);
        } else if (req.requestedBytes == 2) {
            const unsigned idx = (reg - 0x14u) / 2u;
            constexpr unsigned base[]{1000, 100, 200, 300};
            const unsigned counts = idx == 1 && d.clippedRed ? 21504 : base[idx] + d.cycle;
            answer.rx = {static_cast<uint8_t>(counts & 255), static_cast<uint8_t>(counts >> 8)};
            if (idx == 3) { ++d.completedFrames; }
        }
        return answer;
    }
};
Device* Device::current = nullptr;

void testAttemptBinding() {
    Device dev;
    dev.reset();
    ColorSensor sensor;
    UltrasonicSampler sampler{EchoPort{&dev,
        [](void*, uint32_t, uint32_t&) { return true; },
        [](void*) -> std::optional<hardware::detail::EchoPulse> { return std::nullopt; },
        [](void*) { return true; }}};
    expect(sensor.begin() == ColorSensorError::Ok && sampler.begin() == SizeSensorError::Ok,
           "real cooperative acquisition driver initializes with bound mock echo port");
    CooperativeAcquisition app(sensor, sampler, [](void*) { return AcquisitionControl{{true, true, true}, false}; }, nullptr);
    const auto productionBinding = [&](const AcquisitionProfile& profile) -> std::optional<uint32_t> {
        return app.start(profile);   // Exact return conversion in ESP32 main and diagnostic adapters.
    };
    constexpr AcquisitionProfile synthetic{123, CalibrationOrigin::Synthetic, {}, {}, {165, 35, 50, 125}};
    const auto firstToken = productionBinding(synthetic);
    const auto firstId = app.activeAttemptId();
    app.abandon();
    const auto nextToken = productionBinding(synthetic);
    const auto nextId = app.activeAttemptId();
    std::printf("OBS acquisition tokens first=%lu next=%lu internal IDs first=%lu next=%lu\n",
                static_cast<unsigned long>(firstToken.value_or(0)), static_cast<unsigned long>(nextToken.value_or(0)),
                static_cast<unsigned long>(firstId.value_or(0)), static_cast<unsigned long>(nextId.value_or(0)));
    expect(firstToken == firstId && nextToken == nextId && firstToken != nextToken,
           "effective production callback returns unique internal attempt IDs");
    app.abandon();

    auto physical = synthetic;
    physical.origin = CalibrationOrigin::Physical;
    expect(app.start(physical), "reservation returns a stage result for the promoted profile");
    const auto result = app.poll();
    std::printf("OBS Physical origin acquisition error=%d ProfileNotAllowed=%d\n",
                result ? static_cast<int>(result->error) : -1, static_cast<int>(AcquisitionError::ProfileNotAllowed));
    expect(!result || result->error != AcquisitionError::ProfileNotAllowed,
           "production implementation can acquire once physical profile is supplied and approved");
}

void testSensors() {
    Device dev;
    dev.reset();
    ColorSensor sensor;
    ColorReading raw{}, mean{};
    ColorSensorError ret = ColorSensorError::Ok;
    bool adapterInitialized = false;
    for (unsigned i = 0; i < 3; ++i) {
        if (!adapterInitialized) { adapterInitialized = sensor.begin() == ColorSensorError::Ok; }
        ret = sensor.readRaw(raw);
        if (ret == ColorSensorError::ReadFailed) { adapterInitialized = false; }
        std::printf("OBS cold 06/08 adapter attempt=%u readRaw=%u ageUs=%lu rawValid=%d\n", i + 1,
                    static_cast<unsigned>(ret), static_cast<unsigned long>(micros() - dev.enabledAt), raw.valid);
        test_clock::advance(200'000);
    }
    expect(ret == ColorSensorError::Ok && raw.valid,
           "a healthy cold TCS sensor is readable through menu 06/08 initialization and independent retest sequence");
    expect(sensor.readRaw(raw) == ColorSensorError::Ok && raw.valid,
           "same real driver and peripheral succeeds after allowing initial exposure without reinitializing");
    expect(sensor.readAveraged(config::SystemConfig::kColorSampleCount, mean) == ColorSensorError::Ok &&
           mean.valid && mean.red == 109 && mean.green == 209 && mean.blue == 309 && mean.clear == 1009 &&
           dev.completedFrames == 11,
           "10 fresh RGBC exposures and independently calculated rounded average");
    dev.clippedRed = true;
    expect(sensor.readAveraged(10, mean) == ColorSensorError::Saturated && !mean.valid,
           "clipping any RGB channel invalidates full measurement");

    SizeSensor size;
    test_gpio::state = {};
    expect(size.begin() == SizeSensorError::Ok, "ultrasonic raw mode initializes");
    test_gpio::state.echo.waitForRiseUs = 100;
    test_gpio::state.echo.pulseWidthUs = 700;
    float rawMm = 0;
    auto check = size.readDistanceMm(rawMm);
    expect(check == SizeSensorError::Ok && std::abs(rawMm - 120.05f) < 0.001f,
           "HC-SR04 700-us round-trip converts to 120.05 mm");
    check = size.readDistanceMm(rawMm);
    expect(check == SizeSensorError::Ok, "ready echo remains readable on immediate retest");
    std::array<uint32_t, 2> triggers{};
    std::size_t i = 0;
    for (const auto& event : test_gpio::state.calls) {
        if (event.operation == test_gpio::Operation::Write && event.pin == config::Pins::kUltrasonicTrig &&
            event.value == HIGH && i < triggers.size()) {
            triggers[i++] = event.atUs;
        }
    }
    const auto interval = triggers[1] - triggers[0];
    std::printf("OBS back-to-back raw diagnostic trigger interval=%lu us\n", static_cast<unsigned long>(interval));
    expect(i == 2 && interval >= 61'000u, "repeated menu 07 calls honor rated ultrasonic reverberation guard");
    test_gpio::state.echo.waitForRiseUs.reset();
    expect(size.readDistanceMm(rawMm) == SizeSensorError::EchoTimeout && rawMm == 0,
           "missing echo times out without publishing prior distance");

    constexpr SizeCalibration profile{165, 35, 50, 125};
    float diameter = 0;
    const auto oracle = (165.0 * 165.0 - 100.0 * 100.0) / (100.0 + 165.0 * std::cos(35.0 * std::acos(-1.0) / 180.0));
    expect(estimateEc01DiameterMm(100, profile, diameter) && std::abs(diameter - oracle) < 0.00002,
           "EC-01 output agrees with independent angle/geometry calculation");
    expect(!estimateEc01DiameterMm(165, profile, diameter) && diameter == 0,
           "empty ramp reference never yields a fruit diameter");

    constexpr MaturityCategory m[]{MaturityCategory::Mentah, MaturityCategory::SetengahMatang, MaturityCategory::Matang};
    constexpr TargetBin b[]{TargetBin::W1_Mentah, TargetBin::W2_SetengahMatang, TargetBin::W3_Matang};
    constexpr SizeCategory z[]{SizeCategory::Kecil, SizeCategory::Sedang, SizeCategory::Besar};
    constexpr BusinessGrade g[]{BusinessGrade::Ekonomis, BusinessGrade::Standar, BusinessGrade::Premium};
    unsigned correct = 0;
    for (unsigned j = 0; j < 3; ++j) {
        for (unsigned k = 0; k < 3; ++k) {
            const auto out = mapSortingDecision({m[j], z[k], TargetBin::None, BusinessGrade::Unknown, true, "QA"},
                                              {1, CalibrationOrigin::Synthetic});
            if (out.targetBin == b[j] && out.businessGrade == (j == 2 ? g[k] : BusinessGrade::NotApplicable)) {
                ++correct;
            }
        }
    }
    expect(correct == 9, "independent full route/grade matrix agrees for all nine maturity x size combinations");
    expect(!mapSortingDecision({MaturityCategory::Unknown, SizeCategory::Kecil, TargetBin::W1_Mentah,
                              BusinessGrade::NotApplicable, true, "QA"}, {1, CalibrationOrigin::Synthetic}).isRoutable(),
           "unknown maturity ignores injected route");
}

void testOled() {
    Device dev;
    dev.reset();
    Display display;
    expect(display.begin() == DisplayError::Ok, "OLED driver cold init with I2C ACK");
    Wire.setTimeOut(2);
    expect(display.stageStatusFrame("READY", "SCANNER", true) == DisplayError::Ok,
           "stage OLED frame");
    bool chunk = false, frame = false;
    display.stepIncrementalFlush(true, chunk, frame);
    expect(dev.oledAddr == 1 && dev.oledData == 0 && !chunk && !frame && dev.addrTimeout == 2,
           "first healthy OLED slot emits address only at 2-ms timeout");
    display.stepIncrementalFlush(false, chunk, frame);
    expect(dev.oledAddr == 1 && dev.oledData == 0, "mid-pair preemption emits no I2C transaction");
    display.stepIncrementalFlush(true, chunk, frame);
    display.stepIncrementalFlush(true, chunk, frame);
    expect(dev.oledAddr == 2 && dev.oledData == 1 && chunk && dev.dataTimeout == 3 && Wire.getTimeOut() == 2,
           "resume reissues addressing, sends one data chunk and restores shared timeout");

    ColorSensor color;
    UltrasonicSampler sampler;
    FruitPresenceTracker tracker{{{1, CalibrationOrigin::Synthetic}, {165, 35, 50, 125}, 145, 185},
                                 {3, 3, 1000, 300}};
    CooperativeAcquisition acq{color, sampler, [](void*) { return AcquisitionControl{}; }, nullptr};
    GateActuator gate;
    SortingActuator guide;
    OrangeSorter sorter;
    SortingOutcomePipeline pipeline{{}};
    FaultSupervisor supervisor;
    cloud::NetworkWorkerBridge bridge;
    cloud::MonotonicClockPort clock{nullptr, [](void*) { return millis(); }, [](void*) { return micros(); }};
    cloud::NetworkTimeService time{clock, bridge.wifiPort(), bridge.ntpPort()};
    cloud::CloudClient cloudClient{clock, bridge.blynkPort()};
    cloud::OfflineRecordQueue queue;
    ProductionApplication app{{color, sampler, acq, tracker, gate, guide, display, sorter,
                              pipeline, supervisor, bridge, time, cloudClient, queue, clock, {}}};
    ProductionReadinessGates gates{};
    gates.colorSensorReady = gates.sizeSensorReady = gates.displayReady = true;
    expect(app.begin({}), "production app begins under native harness");
    dev.failNextOled = true;
    app.tick(gates);
    expect(!display.isInitialized() && Wire.getTimeOut() == 2 && display.incrementalStats().busErrorCount == 1,
           "failure transaction restores timeout and records the error");
    const auto oldTxCount = dev.oledAddr + dev.oledData;
    for (unsigned i = 0; i < 1000; ++i) {
        test_clock::advance(2000);
        app.tick(gates);
    }
    std::printf("OBS OLED after transient NACK and 1000 safe slots: initialized=%d pending=%d newTx=%u\n",
                display.isInitialized(), display.hasPendingIncrementalFlush(),
                dev.oledAddr + dev.oledData - oldTxCount);
    expect(display.isInitialized() && !display.hasPendingIncrementalFlush(),
           "display frame eventually recovers when an ACKing device returns during safe disarmed slots");
}

int main() {
    testAttemptBinding();
    testSensors();
    testOled();
    std::printf("FAILURES=%u\n", failures);
    return failures ? 1 : 0;
}
