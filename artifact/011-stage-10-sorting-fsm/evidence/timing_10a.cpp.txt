// Isolated ESP32 sensor timing fixture. No actuator, arming or automatic starts.
#include <Arduino.h>
#include <Wire.h>
#include <driver/gpio.h>
#include <esp_timer.h>
#include <soc/gpio_struct.h>

#include <algorithm>
#include <array>

#include "application/CooperativeAcquisition.hpp"
#include "config/Pins.hpp"

using namespace orange_sorter;
using namespace orange_sorter::application;

namespace {

using config::Pins;
using config::SystemConfig;
constexpr gpio_num_t kEcho = static_cast<gpio_num_t>(Pins::kUltrasonicEcho);
static_assert(Pins::kUltrasonicEcho < 32, "Fixture clears pending IRQ via the low GPIO status register");
constexpr uint32_t kTickPeriodUs = SystemConfig::kHealthyTickUs;
constexpr std::size_t kTraceCapacity = 768;

// Register, disable and re-arm from the same loop/core. The port is fixture-only.
// clearPending() runs with the pin interrupt disabled or local IRQ masked.
// Critical sections protect the mailbox; GPIO service lifecycle stays outside.
class FixtureEcho {
public:
    bool begin() {
        if (gpio_install_isr_service(0) != ESP_OK) {
            return false;
        }
        if (gpio_set_intr_type(kEcho, GPIO_INTR_ANYEDGE) != ESP_OK ||
            gpio_isr_handler_add(kEcho, &interrupt, this) != ESP_OK) {
            gpio_uninstall_isr_service();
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
        const bool disabled = gpio_intr_disable(kEcho) == ESP_OK;
        portENTER_CRITICAL(&mux_);
        capture_.cancel();
        clearPending();
        portEXIT_CRITICAL(&mux_);
        return disabled;
    }

    bool arm(uint32_t id, uint32_t& triggerEndUs) {
        if (!drain() || gpio_get_level(kEcho) != 0 || gpio_intr_enable(kEcho) != ESP_OK) {
            return false;
        }
        // Enabling the GPIO IRQ clears its pending bit in this SDK. Do that
        // before TRIG so an early post-trigger edge cannot be cleared by enable.
        portENTER_CRITICAL(&mux_);
        clearPending();
        bool low = gpio_get_level(kEcho) == 0;
        if (low) {
            hardware::detail::triggerPing();
            triggerEndUs = micros();
            low = gpio_get_level(kEcho) == 0;
            if (low) {
                generation_ = id;
                capture_.begin(id, triggerEndUs);
            }
        }
        portEXIT_CRITICAL(&mux_);
        return low;
    }

    static void interrupt(void* context) {
        auto& self = *static_cast<FixtureEcho*>(context);
        portENTER_CRITICAL_ISR(&self.mux_);
        const uint64_t stampUs = esp_timer_get_time();
        self.capture_.edge(self.generation_, gpio_get_level(kEcho) != 0,
                           static_cast<uint32_t>(stampUs), static_cast<uint32_t>(stampUs / 1000u));
        portEXIT_CRITICAL_ISR(&self.mux_);
    }

    static bool startPort(void* context, uint32_t id, uint32_t& triggerEndUs) {
        return static_cast<FixtureEcho*>(context)->arm(id, triggerEndUs);
    }

    static std::optional<hardware::detail::EchoPulse> snapshotPort(void* context) {
        auto& self = *static_cast<FixtureEcho*>(context);
        portENTER_CRITICAL(&self.mux_);
        const auto pulse = self.capture_.snapshot();
        portEXIT_CRITICAL(&self.mux_);
        return pulse;
    }

    static bool stopPort(void* context) {
        return static_cast<FixtureEcho*>(context)->drain();
    }

    portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
    hardware::detail::EchoCapture capture_{};
    uint32_t generation_ = 0;
};

struct TraceRow {
    uint32_t startOffsetUs;
    uint32_t durationUs;
    uint32_t gapUs;
    uint32_t instrumentationUs;
    uint32_t exposureAgeUs;
    uint32_t wireStartOffsetUs;
    uint32_t wireDurationUs;
    uint8_t wireRegister;
    bool hasWire;
    bool write;
    bool wireOk;
    bool restore;
    TickTiming timing;
};

struct RunControl {
    uint32_t startedUs = 0;
    std::optional<uint32_t> stopOffsetUs;
};

FixtureEcho echo;
UltrasonicSampler size{echo.port()};
hardware::ColorSensor color;
RunControl control;
bool echoReady = false;
std::array<TraceRow, kTraceCapacity> trace{};
std::size_t traceCount = 0;
std::size_t dropped = 0;
uint32_t previousStartUs = 0;
uint32_t maxTimestampPairUs = 0;

AcquisitionControl readControl(void* context) {
    const auto& run = *static_cast<const RunControl*>(context);
    // Fixture has no servo or release path. These flags simulate closed hold
    // to exercise timing policy without claiming physical holding validation.
    return {{true, true, true}, run.stopOffsetUs &&
            static_cast<uint32_t>(micros()) - run.startedUs >= *run.stopOffsetUs};
}

CooperativeAcquisition acquisition{color, size, &readControl, &control};

AcquisitionProfile fixtureProfile() {
    constexpr auto atime = config::HardwareConfig::kTcs34725NominalAtime;
    constexpr auto gainX = config::HardwareConfig::kTcs34725NominalGainX;
    // Explicit synthetic profile. Suitable for scheduling only.
    const calibration::ColorReference black{{0, 0, 0, 0, true, 0}, atime, gainX};
    const calibration::ColorReference white{{1000, 1000, 1000, 1000, true, 0}, atime, gainX};
    return {1, models::CalibrationOrigin::Synthetic, black, white,
            {config::HardwareConfig::kHcSr04BaselineDistanceMm,
             config::HardwareConfig::kHcSr04AngleFromRampNormalDeg, 60.0f, 125.0f}};
}

void dump(const AcquisitionResult& result) {
    uint32_t maxTick = 0, maxGap = 0, maxWire = 0, maxInstrumentation = 0;
    unsigned contained = 0, overruns = 0;
    Serial.printf("result,%u,%u,%lu,%u,%u\n", static_cast<unsigned>(result.error),
                  result.measurement.complete, static_cast<unsigned long>(*result.finishedAtMs - *result.startedAtMs),
                  result.colorStatus ? static_cast<unsigned>(*result.colorStatus) : 255u,
                  result.sizeStatus ? static_cast<unsigned>(*result.sizeStatus) : 255u);
    if (control.stopOffsetUs) {
        Serial.printf("local_stop_request_us,%lu\n", static_cast<unsigned long>(*control.stopOffsetUs));
        const auto inhibit = acquisition.inhibitedAtUs();
        const uint32_t inhibitOffset = inhibit ? *inhibit - control.startedUs : 0;
        if (inhibit && inhibitOffset >= *control.stopOffsetUs && result.error == AcquisitionError::Cancelled) {
            const uint32_t response = inhibitOffset - *control.stopOffsetUs;
            Serial.printf("local_stop_inhibit_us,%lu\nlocal_stop_latency_us,%lu\n",
                          static_cast<unsigned long>(inhibitOffset), static_cast<unsigned long>(response));
        } else {
            Serial.println("local_stop_latency_us,not_attributable");
        }
    }
    Serial.printf("max_timestamp_pair_us,%lu\n", static_cast<unsigned long>(maxTimestampPairUs));
    Serial.println("start_us,tick_us,gap_us,record_us,exposure_age_us,wire_start_us,wire_us,register,wire,write,wire_ok,restore,timing");
    for (std::size_t i = 0; i < traceCount; ++i) {
        const auto& row = trace[i];
        maxTick = std::max(maxTick, row.durationUs);
        maxGap = std::max(maxGap, row.gapUs);
        maxWire = std::max(maxWire, row.wireDurationUs);
        maxInstrumentation = std::max(maxInstrumentation, row.instrumentationUs);
        contained += row.timing == TickTiming::Contain;
        overruns += row.timing == TickTiming::Overrun;
        Serial.printf("%lu,%lu,%lu,%lu,%lu,%lu,%lu,%u,%u,%u,%u,%u,%u\n",
                      static_cast<unsigned long>(row.startOffsetUs), static_cast<unsigned long>(row.durationUs),
                      static_cast<unsigned long>(row.gapUs), static_cast<unsigned long>(row.instrumentationUs),
                      static_cast<unsigned long>(row.exposureAgeUs), static_cast<unsigned long>(row.wireStartOffsetUs),
                      static_cast<unsigned long>(row.wireDurationUs), row.wireRegister, row.hasWire, row.write,
                      row.wireOk, row.restore, static_cast<unsigned>(row.timing));
    }
    Serial.printf("captured,dropped,max_tick_us,max_gap_us,max_wire_us,max_record_us,contain,overrun\n"
                  "%u,%u,%lu,%lu,%lu,%lu,%u,%u\n",
                  static_cast<unsigned>(traceCount), static_cast<unsigned>(dropped), static_cast<unsigned long>(maxTick),
                  static_cast<unsigned long>(maxGap), static_cast<unsigned long>(maxWire),
                  static_cast<unsigned long>(maxInstrumentation), contained, overruns);
}

void startRun(std::optional<uint32_t> stopOffsetUs) {
    if (!echoReady || size.begin() != hardware::SizeSensorError::Ok ||
        gpio_set_intr_type(kEcho, GPIO_INTR_ANYEDGE) != ESP_OK) {
        Serial.println("capture_init_failed");
        return;
    }
    // This parameter is under test and is not in effect in production.
    Wire.setTimeOut(SystemConfig::kTimingFixtureWireTimeoutMs);
    if (color.begin() != hardware::ColorSensorError::Ok) {
        Serial.println("color_init_failed");
        return;
    }

    traceCount = dropped = 0;
    previousStartUs = 0;
    maxTimestampPairUs = 0;
    for (unsigned i = 0; i < 64; ++i) {
        const uint32_t start = micros();
        const uint32_t duration = static_cast<uint32_t>(micros()) - start;
        maxTimestampPairUs = std::max(maxTimestampPairUs, duration);
    }
    control = RunControl{micros(), stopOffsetUs};
    if (!acquisition.start(fixtureProfile())) {
        Serial.println("attempt_not_admitted");
    }
}

void serviceRun() {
    const uint32_t start = micros();
    if (traceCount != 0 && start - previousStartUs < kTickPeriodUs) {
        delay(1);
        return;
    }
    const auto result = acquisition.poll();
    const uint32_t end = micros();
    const auto step = acquisition.lastWireStep();
    if (traceCount < trace.size()) {
        auto& row = trace[traceCount];
        row = {start - control.startedUs, end - start, traceCount ? start - previousStartUs : 0,
               0, step ? step->exposureAgeUs : 0, step ? step->startedUs - control.startedUs : 0,
               step ? step->finishedUs - step->startedUs : 0,
               static_cast<uint8_t>(step ? step->reg : 0), step.has_value(), step && step->write,
               step && step->ok, step && step->restoring, acquisition.lastTiming()};
        row.instrumentationUs = micros() - end;
        ++traceCount;
    } else {
        ++dropped;
    }
    previousStartUs = start;
    if (result) {
        dump(*result);
    }
}

}  // namespace

void setup() {
    Serial.begin(SystemConfig::kSerialBaudRate);
    echoReady = echo.begin();
    Serial.println("timing_10a disarmed: n=one sensor attempt, s<us>=one attempt with scheduled local stop");
}

void loop() {
    if (acquisition.active()) {
        serviceRun();
        return;
    }
    if (Serial.available() > 0) {
        const int command = Serial.read();
        if (command == 'n') {
            startRun(std::nullopt);
        } else if (command == 's') {
            const long offset = Serial.parseInt();
            if (offset > 0 && offset < static_cast<long>(SystemConfig::kMeasurementPublicationDeadlineMs * 1000u)) {
                startRun(static_cast<uint32_t>(offset));
            } else {
                Serial.println("stop offset outside the measurement window");
            }
        }
    }
    delay(1);
}
