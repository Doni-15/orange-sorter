// Isolated Full-Composition Integrated Timing & Resource Qualification Fixture (C-08)
//
// Purpose:
// - Observes the ACTUAL integrated firmware stack running together on ESP32:
//     * ProductionApplication (Core 1)
//     * OrangeSorter FSM + FaultSupervisor + SortingOutcomePipeline + OfflineRecordQueue
//     * Esp32NetworkWorker + NetworkWorkerBridge (Core 0, 6,144 B static stack, TLS-only)
//     * Display Alt-O1 incremental 16 B OLED scheduling & bounded recovery
//     * ColorSensor (TCS34725) + Esp32EchoPort + UltrasonicSampler + CooperativeAcquisition
// - Measures Option A metrics under real cross-core, OLED, and sensor bus coexistence:
//     * Healthy tick & gap (<= 4,000 us / <= 5,000 us)
//     * Fault-window tick & gap (<= 8,000 us / <= 10,000 us)
//     * Local stop latency (<= 18,000 us)
//     * Acquisition publication elapsed (< 2,500 ms)
//     * Ultrasonic inter-ping spacing (>= 61,000 us)
//     * BOTH Core-1 loopTask & Core-0 os_net_c0 stack high-water marks (in BYTES)
//     * Free heap / min free heap / max alloc block
//     * Reconnect stress & Esp32NetworkWorker::connectAudit()
//
// Safety contract:
// - Strictly EXCLUDED from production [env:esp32doit-devkit-v1] ELF.
// - Boots strictly DISARMED: servo PWM pins held high-impedance INPUT (ZERO PWM pulses).
// - Production timing gate remains OPEN; never arms physical actuators.
// - Use ONLY on an isolated bench device with isolated test Blynk credentials (if configured).

#include <Arduino.h>
#include <Wire.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cstdio>

#if __has_include("config/Secrets.hpp")
#include "config/Secrets.hpp"
#define ORANGE_SORTER_TI_HAS_SECRETS 1
#else
#include "config/Secrets.hpp.example"
#define ORANGE_SORTER_TI_HAS_SECRETS 0
#endif

#include "application/CooperativeAcquisition.hpp"
#include "application/FaultSupervisor.hpp"
#include "application/FruitPresenceTracker.hpp"
#include "application/OrangeSorter.hpp"
#include "application/ProductionApplication.hpp"
#include "application/SortingOutcomePipeline.hpp"
#include "application/UltrasonicSampler.hpp"
#include "classification/RandomForestClassifier.hpp"
#include "cloud/CloudClient.hpp"
#include "cloud/Esp32NetworkWorker.hpp"
#include "cloud/NetworkTimeService.hpp"
#include "cloud/NetworkWorkerBridge.hpp"
#include "cloud/OfflineRecordQueue.hpp"
#include "config/BlynkConfig.hpp"
#include "config/HardwareConfig.hpp"
#include "config/Pins.hpp"
#include "config/SystemConfig.hpp"
#include "diagnostics/TimingHistogram.hpp"
#include "hardware/ColorSensor.hpp"
#include "hardware/Display.hpp"
#include "hardware/Esp32EchoPort.hpp"
#include "hardware/GateActuator.hpp"
#include "hardware/SortingActuator.hpp"

using namespace orange_sorter;
using namespace orange_sorter::application;
using namespace orange_sorter::calibration;
using namespace orange_sorter::classification;
using namespace orange_sorter::cloud;
using namespace orange_sorter::config;
using namespace orange_sorter::diagnostics;
using namespace orange_sorter::hardware;
using namespace orange_sorter::models;

namespace {

static_assert(sizeof(StackType_t) == 1u, "Expected 1-byte StackType_t on locked ESP32 FreeRTOS");

// Locked Option A timing bounds (unrelaxed).
constexpr uint32_t kOptionAHealthyTickMaxUs = 4000u;
constexpr uint32_t kOptionAHealthyGapMaxUs = 5000u;
constexpr uint32_t kOptionAFaultTickMaxUs = 8000u;
constexpr uint32_t kOptionAFaultGapMaxUs = 10000u;
constexpr uint32_t kOptionALocalStopMaxUs = 18000u;
constexpr uint32_t kOptionAPublicationMaxUs = 2500000u;
constexpr uint32_t kOptionAUltrasonicSpacingMinUs = 61000u;

bool serialReady(void*) { return static_cast<bool>(Serial); }
std::size_t serialAvail(void*) {
    const int avail = Serial.availableForWrite();
    return avail > 0 ? static_cast<std::size_t>(avail) : 0u;
}
std::size_t serialWrite(void*, const uint8_t* data, std::size_t len) {
    return Serial.write(data, len);
}

uint32_t espNowMs(void*) { return millis(); }
uint32_t espNowUs(void*) { return micros(); }

AcquisitionProfile provisionalAcquisitionProfile() {
    constexpr auto atime = HardwareConfig::kTcs34725NominalAtime;
    constexpr auto gainX = HardwareConfig::kTcs34725NominalGainX;
    const ColorReference black{{0, 0, 0, 0, true, 0}, atime, gainX};
    const ColorReference white{{1000, 1000, 1000, 1000, true, 0}, atime, gainX};
    return {
        1u,
        CalibrationOrigin::Provisional,
        black,
        white,
        {HardwareConfig::kHcSr04BaselineDistanceMm,
         HardwareConfig::kHcSr04AngleFromRampNormalDeg,
         SystemConfig::kFruitMinDiameterMm,
         125.0f},
    };
}

PresenceProfile provisionalPresenceProfile() {
    return {
        {1u, CalibrationOrigin::Provisional},
        {HardwareConfig::kHcSr04BaselineDistanceMm,
         HardwareConfig::kHcSr04AngleFromRampNormalDeg,
         SystemConfig::kFruitMinDiameterMm,
         125.0f},
        145.0f,
        185.0f,
    };
}

PresencePolicy provisionalPresencePolicy() {
    return {3u, 3u, 1000u, 300u};
}

SortingPolicy provisionalSortingPolicy() {
    SortingPolicy p{};
    p.motionTimeoutMs = 1500u;
    p.acquisitionTimeoutMs = SystemConfig::kMeasurementPublicationDeadlineMs;
    p.admissionAgeMs = 500u;
    p.decisionAgeMs = 1000u;
    p.guideSettleMs = 200u;
    p.openAllowanceMs = 250u;
    p.holdMs = SystemConfig::kServoSettleHoldNominalMs;
    p.gateClearanceMs = 200u;
    p.releaseTimeoutMs = 2000u;
    p.closedAllowanceMs = 200u;
    p.downstreamClearanceMs = 300u;
    return p;
}

// Actual full-composition static objects (mirrors production main.cpp identically).
Esp32EchoPort gEchoPort;
ColorSensor gColorSensor;
UltrasonicSampler gUltrasonicSampler(gEchoPort.port());
FruitPresenceTracker gPresenceTracker(provisionalPresenceProfile(), provisionalPresencePolicy(), 1u,
                                      CalibrationOrigin::Physical);
GateActuator gGateActuator;
SortingActuator gSortingActuator;
Display gDisplay;
RandomForestClassifier gClassifier;
NetworkWorkerBridge gNetworkBridge;
Esp32NetworkWorker gNetworkWorker;

MonotonicClockPort gClockPort{nullptr, &espNowMs, &espNowUs};
DisplayClockPort gDisplayClockPort{nullptr, &espNowUs};
SerialOutputPort gSerialPort{nullptr, &serialReady, &serialAvail, &serialWrite};

NetworkTimeService gNetTime(gClockPort, gNetworkBridge.wifiPort(), gNetworkBridge.ntpPort());
CloudClient gCloudClient(gClockPort, gNetworkBridge.blynkPort());
OfflineRecordQueue gOfflineQueue;
SortingOutcomePipeline gPipeline(gSerialPort, EventLoggerConfig{EventLogFormat::CsvRow, 32u, true});
FaultSupervisor gFaultSupervisor;

OrangeSorter* gSorterPtr = nullptr;
ProductionApplication* gAppPtr = nullptr;

AcquisitionControl readAcquisitionControl(void*) {
    if (gSorterPtr == nullptr) {
        return {};
    }
    return {gSorterPtr->measurementHold(), gSorterPtr->measurementStopRequested()};
}

CooperativeAcquisition gAcquisition(gColorSensor, gUltrasonicSampler, &readAcquisitionControl, nullptr,
                                    CalibrationOrigin::Physical);

SorterPermission readProductionPermission(void*) {
    if (gAppPtr == nullptr) {
        return {};
    }
    return gAppPtr->effectiveSorterPermission();
}

OrangeSorter gSorter(ProductionBindingTag{}, ProductionSortingBinding{
    buildSorterSensors(gUltrasonicSampler, gAcquisition),
    gPresenceTracker,
    gGateActuator,
    gSortingActuator,
    gClassifier,
    provisionalAcquisitionProfile(),
    provisionalSortingPolicy(),
    &readProductionPermission,
    nullptr,
    false,  // productionTimingGateClosed remains strictly OPEN
});

ProductionApplication gApp({
    gColorSensor,
    gUltrasonicSampler,
    gAcquisition,
    gPresenceTracker,
    gGateActuator,
    gSortingActuator,
    gDisplay,
    gSorter,
    gPipeline,
    gFaultSupervisor,
    gNetworkBridge,
    gNetTime,
    gCloudClient,
    gOfflineQueue,
    gClockPort,
    gDisplayClockPort,
});

ProductionReadinessGates gReadiness{};
bool gColorBeginOk = false;
bool gEchoBeginOk = false;

// Integrated qualification histograms & tracking counters.
TimingHistogram gHealthyTickHist;
TimingHistogram gHealthyGapHist;
TimingHistogram gFaultTickHist;
TimingHistogram gFaultGapHist;
TimingHistogram gLocalStopHist;
TimingHistogram gOledSlotHist;
TimingHistogram gUltrasonicSpacingHist;
TimingHistogram gPublicationWindowHist;

uint32_t gLastPingIdObserved = 0u;
uint32_t gLastPingTimeUs = 0u;
bool gHasLastPingTime = false;
uint32_t gUltrasonicSpacingViolations = 0u;
uint32_t gReconnectResetsIssued = 0u;

void refreshReadinessGates(bool localStopRequested) {
    gReadiness.productionTimingGateClosed = false;   // Locked OPEN
    gReadiness.physicalCalibrationVerified = false;  // Locked Provisional
    gReadiness.actualModelReady = gClassifier.isReady();
    const auto colorBatchFault = gColorSensor.batchFault();
    gReadiness.lastColorError =
        colorBatchFault.value_or(gColorBeginOk ? ColorSensorError::Ok : ColorSensorError::NotInitialized);
    gReadiness.colorSensorReady =
        gColorBeginOk && gColorSensor.initializedWithoutProbe() && !colorBatchFault.has_value();
    gReadiness.sizeSensorReady = gEchoBeginOk && gUltrasonicSampler.captureReady();
    gReadiness.displayReady = gDisplay.isInitialized();
    gReadiness.presenceDrained = gUltrasonicSampler.idle();
    gReadiness.cleanupFailed =
        gColorSensor.batchCleanupFailed() || gUltrasonicSampler.captureCleanupFailed();
    gReadiness.timingOverrunObserved = (gAcquisition.lastTiming() == TickTiming::Overrun);
    gReadiness.localStopRequested = localStopRequested;
    gReadiness.gatePathClear = false;
    gReadiness.downstreamClear = false;
    gReadiness.presencePingId = 0u;
    gReadiness.presenceSampleUpdated = false;
    gReadiness.lastSizeError = SizeSensorError::Ok;
    gReadiness.lastAcquisitionError = AcquisitionError::Ok;
}

void observeUltrasonicSpacing() {
    const auto sample = gUltrasonicSampler.lastCapturedPresence();
    if (!sample.has_value() || sample->pingId == 0u || sample->pingId == gLastPingIdObserved) {
        return;
    }
    const uint32_t nowUs = micros();
    if (gHasLastPingTime) {
        const uint32_t spacingUs = elapsedMicros(gLastPingTimeUs, nowUs);
        gUltrasonicSpacingHist.record(spacingUs);
        if (spacingUs < kOptionAUltrasonicSpacingMinUs) {
            ++gUltrasonicSpacingViolations;
        }
    }
    gLastPingIdObserved = sample->pingId;
    gLastPingTimeUs = nowUs;
    gHasLastPingTime = true;
}

void printHistogram(const char* name, const TimingHistogram& hist, uint32_t boundUs, bool isMinBound) {
    const bool hasSamples = (hist.totalCount() > 0u);
    const bool withinBound = !hasSamples
        ? false
        : (isMinBound ? (hist.minUs() >= boundUs) : (hist.maxUs() <= boundUs));
    Serial.printf(
        "HIST,%s,count=%lu,dropped=%lu,min_us=%lu,p50_us=%lu,p95_us=%lu,p99_us=%lu,max_us=%lu,"
        "mean_us=%lu,bound_%s_us=%lu,within=%s\n",
        name,
        static_cast<unsigned long>(hist.totalCount()),
        static_cast<unsigned long>(hist.droppedCount()),
        static_cast<unsigned long>(hist.minUs()),
        static_cast<unsigned long>(hist.percentileUs(50u)),
        static_cast<unsigned long>(hist.percentileUs(95u)),
        static_cast<unsigned long>(hist.percentileUs(99u)),
        static_cast<unsigned long>(hist.maxUs()),
        static_cast<unsigned long>(hist.meanUs()),
        isMinBound ? "min" : "max",
        static_cast<unsigned long>(boundUs),
        hasSamples ? (withinBound ? "PASS" : "FAIL") : "NOT_SAMPLED"
    );
}

void printSummary() {
    const auto st = gApp.status(gReadiness);
    const auto audit = Esp32NetworkWorker::connectAudit();
    const uint32_t freeHeap = ESP.getFreeHeap();
    const uint32_t minFreeHeap = ESP.getMinFreeHeap();
    const uint32_t maxAlloc = ESP.getMaxAllocHeap();
    const UBaseType_t core1LoopStackHwmBytes = uxTaskGetStackHighWaterMark(nullptr);

    Serial.println("=== TIMING_INTEGRATED SUMMARY (GATE_STATUS=OPEN, MODE=DISARMED) ===");
    printHistogram("healthy_tick", gHealthyTickHist, kOptionAHealthyTickMaxUs, false);
    printHistogram("healthy_gap", gHealthyGapHist, kOptionAHealthyGapMaxUs, false);
    printHistogram("fault_tick", gFaultTickHist, kOptionAFaultTickMaxUs, false);
    printHistogram("fault_gap", gFaultGapHist, kOptionAFaultGapMaxUs, false);
    printHistogram("local_stop", gLocalStopHist, kOptionALocalStopMaxUs, false);
    printHistogram("oled_slot", gOledSlotHist, kOptionAHealthyTickMaxUs, false);
    printHistogram("ultrasonic_spacing", gUltrasonicSpacingHist, kOptionAUltrasonicSpacingMinUs, true);
    printHistogram("publication_window", gPublicationWindowHist, kOptionAPublicationMaxUs, false);

    Serial.printf(
        "MEM,free_heap=%lu,min_free_heap=%lu,max_alloc=%lu,"
        "core1_loop_stack_hwm_bytes=%lu,core0_worker_stack_hwm_bytes=%lu,core0_worker_stack_alloc_bytes=%lu\n",
        static_cast<unsigned long>(freeHeap),
        static_cast<unsigned long>(minFreeHeap),
        static_cast<unsigned long>(maxAlloc),
        static_cast<unsigned long>(core1LoopStackHwmBytes * sizeof(StackType_t)),
        static_cast<unsigned long>(st.bridgeDiagnostics.stackHighWaterBytes),
        static_cast<unsigned long>(Esp32NetworkWorker::kStaticStackBytes)
    );
    Serial.printf(
        "NET_C0,wifi=%u,ntp=%u,blynk=%u,stalled=%u,connect_attempts=%lu,last_conn_ms=%lu,"
        "max_conn_ms=%lu,budget_exceeded=%lu,resets_issued=%lu,tx_drops=%lu,ctrl_drops=%lu\n",
        st.wifiConnected ? 1u : 0u,
        st.ntpSynchronized ? 1u : 0u,
        st.blynkConnected ? 1u : 0u,
        st.workerStalled ? 1u : 0u,
        static_cast<unsigned long>(audit.connectAttempts),
        static_cast<unsigned long>(audit.lastConnectDurationMs),
        static_cast<unsigned long>(audit.maxConnectDurationMs),
        static_cast<unsigned long>(audit.loopBudgetExceededCount),
        static_cast<unsigned long>(gReconnectResetsIssued),
        static_cast<unsigned long>(st.bridgeDiagnostics.telemetryDropFullCount),
        static_cast<unsigned long>(st.bridgeDiagnostics.controlDropFullCount)
    );
    Serial.printf(
        "OLED,init=%u,degraded=%u,chunks_sent=%lu,frames_done=%lu,preempts=%lu,bus_errs=%lu,"
        "recov_attempts=%lu,recov_ok=%lu,max_chunk_us=%lu\n",
        gDisplay.isInitialized() ? 1u : 0u,
        st.displayStats.degraded ? 1u : 0u,
        static_cast<unsigned long>(st.displayStats.totalChunksSent),
        static_cast<unsigned long>(st.displayStats.framesCompleted),
        static_cast<unsigned long>(st.displayStats.preemptCount),
        static_cast<unsigned long>(st.displayStats.busErrorCount),
        static_cast<unsigned long>(st.displayStats.recoveryAttempts),
        static_cast<unsigned long>(st.displayStats.recoverySuccesses),
        static_cast<unsigned long>(st.displayStats.maxChunkDurationUs)
    );
    Serial.printf(
        "BUS,color_ready=%u,size_ready=%u,us_spacing_violations=%lu,ticks=%lu,app_max_tick_us=%lu\n",
        gReadiness.colorSensorReady ? 1u : 0u,
        gReadiness.sizeSensorReady ? 1u : 0u,
        static_cast<unsigned long>(gUltrasonicSpacingViolations),
        static_cast<unsigned long>(st.tickCount),
        static_cast<unsigned long>(st.maxTickDurationUs)
    );
}

void runIntegratedBurst(uint32_t iterations, bool triggerReconnectStress) {
    Serial.printf("BURST_START,iters=%lu,reconnect_stress=%u\n",
                  static_cast<unsigned long>(iterations),
                  triggerReconnectStress ? 1u : 0u);
    uint32_t prevTickEndUs = micros();
    char lineBuf[32]{};
    for (uint32_t i = 0u; i < iterations; ++i) {
        if ((i % 200u) == 0u && gDisplay.isInitialized()) {
            std::snprintf(lineBuf, sizeof(lineBuf), "TI #%lu %s",
                          static_cast<unsigned long>(i),
                          triggerReconnectStress ? "RECON" : "BASE");
            (void)gDisplay.stageStatusFrame("TIMING_INT", lineBuf, gCloudClient.status().blynkConnected);
        }
        if (triggerReconnectStress && (i % 500u) == 250u) {
            if (gNetworkBridge.requestWorkerReset()) {
                ++gReconnectResetsIssued;
            }
        }
        refreshReadinessGates(false);
        const uint32_t tStart = micros();
        const uint32_t gapUs = elapsedMicros(prevTickEndUs, tStart);
        if (i > 0u) {
            gHealthyGapHist.record(gapUs);
        }
        const auto res = gApp.tick(gReadiness);
        const uint32_t tEnd = micros();
        prevTickEndUs = tEnd;
        gHealthyTickHist.record(elapsedMicros(tStart, tEnd));
        if (res.displayChunkSent) {
            gOledSlotHist.record(gDisplay.incrementalStats().lastChunkDurationUs);
        }
        observeUltrasonicSpacing();
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    Serial.println("BURST_DONE");
    printSummary();
}

void runLocalStopAndFaultBurst() {
    Serial.println("FAULT_STOP_PROBE_START");
    uint32_t prevEndUs = micros();
    for (uint32_t i = 0u; i < 16u; ++i) {
        refreshReadinessGates(true);
        const uint32_t t0 = micros();
        if (i > 0u) {
            gFaultGapHist.record(elapsedMicros(prevEndUs, t0));
        }
        gApp.disarm();
        (void)gApp.tick(gReadiness);
        const uint32_t t1 = micros();
        prevEndUs = t1;
        const uint32_t dtUs = elapsedMicros(t0, t1);
        gFaultTickHist.record(dtUs);
        if (i == 0u) {
            gLocalStopHist.record(dtUs);
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    refreshReadinessGates(false);
    Serial.println("FAULT_STOP_PROBE_DONE");
    printSummary();
}

void runPublicationWindowProbe() {
    Serial.println("PUBLICATION_PROBE_START (DISARMED sensor-bus read-only window)");
    const uint32_t t0 = micros();
    for (uint32_t i = 0u; i < 64u; ++i) {
        refreshReadinessGates(false);
        (void)gApp.tick(gReadiness);
        observeUltrasonicSpacing();
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    const uint32_t elapsedUs = elapsedMicros(t0, micros());
    gPublicationWindowHist.record(elapsedUs);
    Serial.printf("PUBLICATION_PROBE_DONE,elapsed_us=%lu\n", static_cast<unsigned long>(elapsedUs));
    printSummary();
}

void resetHistograms() {
    gHealthyTickHist.reset();
    gHealthyGapHist.reset();
    gFaultTickHist.reset();
    gFaultGapHist.reset();
    gLocalStopHist.reset();
    gOledSlotHist.reset();
    gUltrasonicSpacingHist.reset();
    gPublicationWindowHist.reset();
    gUltrasonicSpacingViolations = 0u;
    gReconnectResetsIssued = 0u;
    Serial.println("HISTOGRAMS_RESET_OK");
}

void printHelp() {
    Serial.println("timing_integrated DISARMED (Full ProductionApplication + Core-0 Worker + OLED + Bus):");
    Serial.println("  b = 2000-tick integrated baseline burst (Core-1 + Core-0 + OLED + ultrasonic)");
    Serial.println("  r = 2000-tick reconnect-stress + OLED coexistence burst");
    Serial.println("  l = local-stop & fault-window tick/gap latency probe");
    Serial.println("  p = publication-window & ultrasonic-spacing coexistence probe");
    Serial.println("  s = print full histograms, stack HWMs (bytes), heap & connect audit");
    Serial.println("  z = reset histograms");
    Serial.println("  ? = help");
}

}  // namespace

void setup() {
    // SAFETY FIRST: Keep both servo PWM pins high-impedance INPUT (ZERO PWM pulses).
    pinMode(Pins::kServoGateS1Pwm, INPUT);
    pinMode(Pins::kServoGuideS2Pwm, INPUT);
    pinMode(Pins::kUltrasonicTrig, OUTPUT);
    digitalWrite(Pins::kUltrasonicTrig, LOW);
    pinMode(Pins::kUltrasonicEcho, INPUT);

    Serial.begin(SystemConfig::kSerialBaudRate);
    delay(150);

    gSorterPtr = &gSorter;
    gAppPtr = &gApp;

    gColorBeginOk = (gColorSensor.begin() == ColorSensorError::Ok);
    gEchoBeginOk = gEchoPort.begin() && (gUltrasonicSampler.begin() == SizeSensorError::Ok);
    gReadiness.displayReady = (gDisplay.begin() == DisplayError::Ok);

    // Lock Option-A runtime I2C timeout (provisional 2 ms) after cold init.
    Wire.setTimeOut(SystemConfig::kTimingFixtureWireTimeoutMs);

    // Start single dedicated static Core-0 network worker (6,144 B stack, TLS-only).
    gReadiness.networkWorkerStarted = gNetworkWorker.start(gNetworkBridge);

    ProductionAppConfig appCfg{};
    if (ORANGE_SORTER_TI_HAS_SECRETS != 0 &&
        !isPlaceholderNetworkSecret(orange_sorter::secrets::kWifiSsid, false) &&
        !isPlaceholderNetworkSecret(orange_sorter::secrets::kWifiPassword, true)) {
        appCfg.network.credentials.ssid = orange_sorter::secrets::kWifiSsid;
        appCfg.network.credentials.password = orange_sorter::secrets::kWifiPassword;
        if (!isPlaceholderNetworkSecret(BLYNK_TEMPLATE_ID, false) &&
            !isPlaceholderNetworkSecret(BLYNK_AUTH_TOKEN, false)) {
            appCfg.cloud.credentials.templateId = BLYNK_TEMPLATE_ID;
            appCfg.cloud.credentials.templateName = BLYNK_TEMPLATE_NAME;
            appCfg.cloud.credentials.authToken = BLYNK_AUTH_TOKEN;
        }
    }
    const bool appOk = gApp.begin(appCfg);
    refreshReadinessGates(false);

    Serial.printf("TIMING_INTEGRATED_BOOT,app=%u,color=%u,size=%u,oled=%u,net_c0=%u,secrets=%u\n",
                  appOk ? 1u : 0u,
                  gColorBeginOk ? 1u : 0u,
                  gEchoBeginOk ? 1u : 0u,
                  gReadiness.displayReady ? 1u : 0u,
                  gReadiness.networkWorkerStarted ? 1u : 0u,
                  ORANGE_SORTER_TI_HAS_SECRETS);
    printHelp();
    printSummary();
}

void loop() {
    if (Serial.available() > 0) {
        const int ch = Serial.read();
        switch (ch) {
            case 'b': case 'B': runIntegratedBurst(2000u, false); break;
            case 'r': case 'R': runIntegratedBurst(2000u, true); break;
            case 'l': case 'L': runLocalStopAndFaultBurst(); break;
            case 'p': case 'P': runPublicationWindowProbe(); break;
            case 's': case 'S': printSummary(); break;
            case 'z': case 'Z': resetHistograms(); break;
            case '?': printHelp(); break;
            default: break;
        }
    }
    refreshReadinessGates(false);
    (void)gApp.tick(gReadiness);
    observeUltrasonicSpacing();
    delay(2);
}
