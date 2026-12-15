// Auto-exported single-source Arduino IDE sketch (OrangeSorter.ino)
// Source of truth: code_hardware/src/main.cpp (Orange Sorter, FASILKOMTI USU)
// Production boots strictly DISARMED; diagnostics (STD-DIAG-01) and Secrets.hpp are excluded.

// Orange Sorter — Complete Integrated Production Firmware (Locked DISARMED)
//
// Composition status:
// - Integrates ALL Stage 1..16 + Milestone B (Core-0 static network worker) +
//   Milestone C (Alt-O1 16-byte incremental OLED refresh) modules cleanly.
// - Boots strictly DISARMED: servo PWM pins held INPUT (zero unintended pulses),
//   ProductionTimingGate=OPEN, PhysicalCalibration=PROVISIONAL, AIModel=ModelNotReady.
// - Diagnostic & manual actuator commands (STD-DIAG-01) are STRICTLY EXCLUDED from this ELF.
// - Use [env:hardware_diagnostics] for interactive Serial commissioning and
//   [env:timing_10a] / [env:timing_14_blynk] for empirical ESP32 timing qualification.

#include <Arduino.h>
#include <Wire.h>
#include <driver/gpio.h>
#include <esp_timer.h>
#include <soc/gpio_struct.h>

#if __has_include("src/config/Secrets.hpp")
#include "src/config/Secrets.hpp"
#define ORANGE_SORTER_MAIN_HAS_SECRETS 1
#else
#include "src/config/Secrets.hpp.example"
#define ORANGE_SORTER_MAIN_HAS_SECRETS 0
#endif

#include "src/application/CooperativeAcquisition.hpp"
#include "src/application/FaultSupervisor.hpp"
#include "src/application/FruitPresenceTracker.hpp"
#include "src/application/OrangeSorter.hpp"
#include "src/application/ProductionApplication.hpp"
#include "src/application/SortingOutcomePipeline.hpp"
#include "src/application/UltrasonicSampler.hpp"
#include "src/classification/RandomForestClassifier.hpp"
#include "src/cloud/CloudClient.hpp"
#include "src/cloud/Esp32NetworkWorker.hpp"
#include "src/cloud/NetworkTimeService.hpp"
#include "src/cloud/NetworkWorkerBridge.hpp"
#include "src/cloud/OfflineRecordQueue.hpp"
#include "src/config/BlynkConfig.hpp"
#include "src/config/HardwareConfig.hpp"
#include "src/config/Pins.hpp"
#include "src/config/SystemConfig.hpp"
#include "src/hardware/ColorSensor.hpp"
#include "src/hardware/Display.hpp"
#include "src/hardware/GateActuator.hpp"
#include "src/hardware/SortingActuator.hpp"
#include "src/utils/Logger.hpp"

using namespace orange_sorter;
using namespace orange_sorter::application;
using namespace orange_sorter::calibration;
using namespace orange_sorter::classification;
using namespace orange_sorter::cloud;
using namespace orange_sorter::config;
using namespace orange_sorter::hardware;
using namespace orange_sorter::models;

namespace {

constexpr const char* kTag = "PROD";
constexpr gpio_num_t kEchoPin = static_cast<gpio_num_t>(Pins::kUltrasonicEcho);
static_assert(Pins::kUltrasonicEcho < 32, "Echo IRQ clear assumes GPIO < 32");

// Production GPIO edge-capture port for HC-SR04 (single-owner Core 1 + ISR mailbox).
class Esp32EchoPort {
public:
    bool begin() {
        const esp_err_t isrErr = gpio_install_isr_service(0);
        if (isrErr != ESP_OK && isrErr != ESP_ERR_INVALID_STATE) {
            return false;
        }
        if (gpio_set_intr_type(kEchoPin, GPIO_INTR_ANYEDGE) != ESP_OK ||
            gpio_isr_handler_add(kEchoPin, &isrHandler, this) != ESP_OK) {
            return false;
        }
        return drain();
    }

    EchoPort port() {
        return {this, &startPort, &snapshotPort, &stopPort};
    }

private:
    void clearPending() {
        GPIO.status_w1tc = uint32_t{1} << Pins::kUltrasonicEcho;
    }

    bool drain() {
        const bool disabled = (gpio_intr_disable(kEchoPin) == ESP_OK);
        portENTER_CRITICAL(&mux_);
        capture_.cancel();
        clearPending();
        portEXIT_CRITICAL(&mux_);
        return disabled;
    }

    bool arm(uint32_t id, uint32_t& triggerEndUs) {
        if (!drain() || gpio_get_level(kEchoPin) != 0 || gpio_intr_enable(kEchoPin) != ESP_OK) {
            return false;
        }
        portENTER_CRITICAL(&mux_);
        clearPending();
        bool low = (gpio_get_level(kEchoPin) == 0);
        if (low) {
            hardware::detail::triggerPing();
            triggerEndUs = micros();
            low = (gpio_get_level(kEchoPin) == 0);
            if (low) {
                generation_ = id;
                capture_.begin(id, triggerEndUs);
            }
        }
        portEXIT_CRITICAL(&mux_);
        return low;
    }

    static void IRAM_ATTR isrHandler(void* ctx) {
        auto& self = *static_cast<Esp32EchoPort*>(ctx);
        portENTER_CRITICAL_ISR(&self.mux_);
        const uint64_t stampUs = esp_timer_get_time();
        self.capture_.edge(self.generation_, gpio_get_level(kEchoPin) != 0,
                           static_cast<uint32_t>(stampUs), static_cast<uint32_t>(stampUs / 1000u));
        portEXIT_CRITICAL_ISR(&self.mux_);
    }

    static bool startPort(void* ctx, uint32_t id, uint32_t& triggerEndUs) {
        return static_cast<Esp32EchoPort*>(ctx)->arm(id, triggerEndUs);
    }
    static std::optional<hardware::detail::EchoPulse> snapshotPort(void* ctx) {
        auto& self = *static_cast<Esp32EchoPort*>(ctx);
        portENTER_CRITICAL(&self.mux_);
        const auto pulse = self.capture_.snapshot();
        portEXIT_CRITICAL(&self.mux_);
        return pulse;
    }
    static bool stopPort(void* ctx) {
        return static_cast<Esp32EchoPort*>(ctx)->drain();
    }

    portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
    hardware::detail::EchoCapture capture_{};
    uint32_t generation_ = 0u;
};

// Bounded non-blocking HardwareSerial output port for Stage 11/12 SortingOutcomePipeline.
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

// Provisional design profiles (CalibrationOrigin::Provisional -> fail-closed until Stage 5B).
AcquisitionProfile provisionalAcquisitionProfile() {
    constexpr auto atime = HardwareConfig::kTcs34725NominalAtime;
    constexpr auto gainX = HardwareConfig::kTcs34725NominalGainX;
    const ColorReference black{{0, 0, 0, 0, true, 0}, atime, gainX};
    const ColorReference white{{1000, 1000, 1000, 1000, true, 0}, atime, gainX};
    return {
        1u,
        CalibrationOrigin::Provisional,  // Never fabricated as Physical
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

// Static production objects (zero application heap allocation).
Esp32EchoPort gEchoPort;
ColorSensor gColorSensor;
UltrasonicSampler gUltrasonicSampler(gEchoPort.port());
FruitPresenceTracker gPresenceTracker(provisionalPresenceProfile(), provisionalPresencePolicy());
GateActuator gGateActuator;
SortingActuator gSortingActuator;
Display gDisplay;
RandomForestClassifier gClassifier;  // Fail-closed ModelNotReady until Stage 8B RF export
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

// Forward reference wired cleanly through static pointers.
OrangeSorter* gSorterPtr = nullptr;
ProductionApplication* gAppPtr = nullptr;

AcquisitionControl readAcquisitionControl(void*) {
    if (gSorterPtr == nullptr) {
        return {};
    }
    return {gSorterPtr->measurementHold(), gSorterPtr->measurementStopRequested()};
}

CooperativeAcquisition gAcquisition(gColorSensor, gUltrasonicSampler, &readAcquisitionControl, nullptr);

SorterSensors buildProductionSensors() {
    SorterSensors s{};
    s.context = &gAcquisition;
    s.presence = [](void*) -> std::optional<PresenceSample> {
        return gUltrasonicSampler.pollCapturedPresence();
    };
    s.drainPresence = [](void*) -> bool {
        return gUltrasonicSampler.cancelCapture();
    };
    s.start = [](void*, const AcquisitionProfile& prof) -> std::optional<uint32_t> {
        return gAcquisition.start(prof);
    };
    s.poll = [](void*) -> std::optional<AcquisitionResult> {
        return gAcquisition.poll();
    };
    s.active = [](void*) -> bool {
        return gAcquisition.active();
    };
    s.heldColorPhase = [](void*) -> bool {
        return gAcquisition.inColorPhase();
    };
    s.abandon = [](void*) {
        gAcquisition.abandon();
    };
    return s;
}

SorterPermission readProductionPermission(void*) {
    if (gAppPtr == nullptr) {
        return {};
    }
    return gAppPtr->effectiveSorterPermission();
}

OrangeSorter gSorter(ProductionBindingTag{}, ProductionSortingBinding{
    buildProductionSensors(),
    gPresenceTracker,
    gGateActuator,
    gSortingActuator,
    gClassifier,
    provisionalAcquisitionProfile(),
    provisionalSortingPolicy(),
    &readProductionPermission,
    nullptr,
    false,  // productionTimingGateClosed = OPEN (fail-closed)
    false,  // productionArmed = DISARMED (fail-closed)
    false,  // modelReady = ModelNotReady (fail-closed)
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

// Refresh dynamic runtime readiness fields without hidden I2C bus probes (never calls
// ColorSensor::isReady() inside loop() so STD-I2C-01 single ownership & Option A stay intact).
void refreshReadinessGates() {
    gReadiness.productionTimingGateClosed = false;   // Locked OPEN pending empirical timing acceptance
    gReadiness.physicalCalibrationVerified = false;  // Locked pending Stage 5B physical bench
    gReadiness.actualModelReady = gClassifier.isReady();
    const auto colorBatchFault = gColorSensor.batchFault();
    gReadiness.lastColorError = colorBatchFault.value_or(ColorSensorError::Ok);
    gReadiness.colorSensorReady = gColorBeginOk && !colorBatchFault.has_value();
    gReadiness.displayReady = gDisplay.isInitialized();
    gReadiness.presenceDrained = gUltrasonicSampler.idle();
}

}  // namespace

void setup() {
    // SAFETY FIRST: Keep both servo PWM pins high-impedance inputs on boot (zero pulses).
    pinMode(Pins::kServoGateS1Pwm, INPUT);
    pinMode(Pins::kServoGuideS2Pwm, INPUT);
    pinMode(Pins::kUltrasonicTrig, OUTPUT);
    digitalWrite(Pins::kUltrasonicTrig, LOW);
    pinMode(Pins::kUltrasonicEcho, INPUT);

    Serial.begin(SystemConfig::kSerialBaudRate);
    delay(150);

    gSorterPtr = &gSorter;
    gAppPtr = &gApp;

    // Initialize Core-1 sensors & optional OLED safely without arming actuators.
    // Cold init keeps ESP32 default 50 ms Wire timeout so Adafruit_SSD1306::display()
    // initial 128-byte clear (~11.5 ms @ 100 kHz) succeeds cleanly during DISARMED boot.
    gReadiness.productionTimingGateClosed = false;   // OPEN pending timing_10a + timing_14_blynk
    gReadiness.physicalCalibrationVerified = false;  // Pending Stage 5B physical bench
    gReadiness.actualModelReady = gClassifier.isReady();
    gColorBeginOk = (gColorSensor.begin() == ColorSensorError::Ok);
    gReadiness.colorSensorReady = gColorBeginOk;
    gReadiness.sizeSensorReady = gEchoPort.begin() &&
                                 (gUltrasonicSampler.begin() == SizeSensorError::Ok);
    gReadiness.displayReady = (gDisplay.begin() == DisplayError::Ok);

    // Lock Option-A runtime I2C timeout (provisional 2 ms matching timing_10a) for Core-1 loop().
    // Display::stepIncrementalFlush() scopes 2 ms (addr) / temporary 3 ms (16 B data) via RAII.
    Wire.setTimeOut(SystemConfig::kTimingFixtureWireTimeoutMs);

    // Start single dedicated static Core-0 network worker (Alt-B3 + Alt-B2).
    gReadiness.networkWorkerStarted = gNetworkWorker.start(gNetworkBridge);

    ProductionAppConfig appCfg{};
    if (ORANGE_SORTER_MAIN_HAS_SECRETS != 0 &&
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

    OS_LOG_INFO(kTag, "====================================================");
    OS_LOG_INFO(kTag, "%s — Integrated Production Composition (%s)",
                SystemConfig::kFirmwareName, SystemConfig::kHardwareRevision);
    OS_LOG_INFO(kTag, "COMPOSITION=COMPLETE_STAGES_1_TO_16 | MODE=DISARMED");
    OS_LOG_INFO(kTag, "GATES: timing=OPEN cal=PROVISIONAL model=%s secrets=%s",
                gClassifier.isReady() ? "READY" : "ModelNotReady",
                ORANGE_SORTER_MAIN_HAS_SECRETS ? "LOCAL_PRESENT" : "PLACEHOLDER_DISABLED");
    OS_LOG_INFO(kTag, "HW: color=%s size=%s oled=%s net_worker_c0=%s app=%s",
                gReadiness.colorSensorReady ? "OK" : "UNAVAILABLE",
                gReadiness.sizeSensorReady ? "OK" : "UNAVAILABLE",
                gReadiness.displayReady ? "OK" : "DEFERRED/NA",
                gReadiness.networkWorkerStarted ? "STARTED" : "FAILED",
                appOk ? "OK" : "FAILED");
    OS_LOG_INFO(kTag, "GPIO: SDA=%u SCL=%u TRIG=%u ECHO=%u S1=%u(INPUT) S2=%u(INPUT)",
                Pins::kI2cSda, Pins::kI2cScl, Pins::kUltrasonicTrig, Pins::kUltrasonicEcho,
                Pins::kServoGateS1Pwm, Pins::kServoGuideS2Pwm);
    OS_LOG_INFO(kTag, "Blynk: V%u..V%u | Diagnostics CLI: EXCLUDED from production ELF",
                BlynkPins::kRed, BlynkPins::kSystemReadyIndicator);
    OS_LOG_INFO(kTag, "====================================================");

    if (gReadiness.displayReady) {
        (void)gDisplay.stageStatusFrame("DISARMED", "TIMING/CAL/RF GATE", false);
    }
}

void loop() {
    refreshReadinessGates();
    (void)gApp.tick(gReadiness);
    if (gApp.isDisarmed()) {
        // Gentle yield only while DISARMED & idle (never used during active sorting).
        delay(2);
    }
}
