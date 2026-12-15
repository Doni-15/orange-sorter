// Isolated ESP32 WiFi / NTP / Blynk timing & vendor-header qualification fixture.
// Zero actuators, zero sorting sensors, zero production arming.
// Use ONLY against an isolated test Blynk device/template (never production dashboard).

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#if __has_include("config/Secrets.hpp")
#include "config/Secrets.hpp"
#define ORANGE_SORTER_HAS_LOCAL_SECRETS 1
#else
#include "config/Secrets.hpp.example"
#define ORANGE_SORTER_HAS_LOCAL_SECRETS 0
#endif

#define BLYNK_NO_DEFAULT_BANNER
#define BLYNK_TIMEOUT_MS 2000UL
#define BLYNK_RUN_YIELD() vTaskDelay(pdMS_TO_TICKS(1))
#define NO_GLOBAL_BLYNK
#include <BlynkSimpleEsp32_SSL.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <time.h>

#include "config/BlynkConfig.hpp"
#include "config/Pins.hpp"
#include "config/SystemConfig.hpp"
#include "diagnostics/TimingHistogram.hpp"

using orange_sorter::config::BlynkPins;
using orange_sorter::config::BlynkRuntimeConfig;
using orange_sorter::config::Pins;
using orange_sorter::config::SystemConfig;
using orange_sorter::diagnostics::TimingHistogram;
using orange_sorter::diagnostics::elapsedMicros;
using orange_sorter::diagnostics::isPlaceholderCredential;

namespace {

constexpr uint32_t kRunSampleCount = 100u;
constexpr uint32_t kWriteSampleCount = 15u;
constexpr uint32_t kRateLimitMs = 100u;
constexpr uint32_t kBoundedBlynkConnectTimeoutMs = 4500u;
constexpr uint32_t kBoundedBlynkSocketTimeoutMs = 2000u;
constexpr uint32_t kBoundedTlsHandshakeTimeoutSec = 2u;

class BoundedFixtureClientSecure : public WiFiClientSecure {
public:
    BoundedFixtureClientSecure() {
        applyBoundedTimeouts();
    }

    void setHandshakeTimeout(unsigned long /*ignoredVendor30s*/) {
        applyBoundedTimeouts();
    }

private:
    void applyBoundedTimeouts() {
        WiFiClientSecure::setConnectionTimeout(kBoundedBlynkSocketTimeoutMs);
        WiFiClientSecure::setTimeout(kBoundedBlynkSocketTimeoutMs);
        WiFiClientSecure::setHandshakeTimeout(kBoundedTlsHandshakeTimeoutSec);
    }
};

using BoundedFixtureTransport = BlynkArduinoClientSecure<BoundedFixtureClientSecure>;

class BoundedFixtureBlynk : public BlynkWifi<BoundedFixtureTransport> {
    using Base = BlynkProtocol<BoundedFixtureTransport>;
public:
    explicit BoundedFixtureBlynk(BoundedFixtureTransport& transp)
        : BlynkWifi<BoundedFixtureTransport>(transp) {}

    // N-04: Outer connect poll loop budget; synchronous lwIP DNS lookup is measured inside total
    // elapsed time and enforced post-run() so overruns are never reported as within budget.
    bool connectBounded(uint32_t loopBudgetMs) {
        this->conn.disconnect();
        this->state = Base::CONNECTING;
        vTaskDelay(pdMS_TO_TICKS(1));
        const uint32_t started = millis();
        bool exceeded = false;
        while (this->state == Base::CONNECTING &&
               static_cast<uint32_t>(millis() - started) < loopBudgetMs) {
            if (WiFi.status() != WL_CONNECTED) {
                break;
            }
            const bool stepOk = this->run();
            if (static_cast<uint32_t>(millis() - started) >= loopBudgetMs) {
                exceeded = true;
                break;
            }
            if (this->state == Base::CONNECTED) {
                return true;
            }
            if (this->isTokenInvalid() || this->state == Base::DISCONNECTED) {
                break;
            }
            if (!stepOk && !this->conn.connected()) {
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(1));
        }
        if (static_cast<uint32_t>(millis() - started) >= loopBudgetMs) {
            exceeded = true;
        }
        if (exceeded || this->state != Base::CONNECTED) {
            this->conn.disconnect();
            this->state = Base::DISCONNECTED;
            return false;
        }
        return true;
    }
};

BoundedFixtureClientSecure gFixtureClient;
BoundedFixtureTransport gFixtureTransport(gFixtureClient);
BoundedFixtureBlynk gBlynk(gFixtureTransport);

volatile uint32_t gV4CallbackCount = 0u;
volatile int32_t gLastV4Value = -1;

TimingHistogram gWifiBeginHist;
TimingHistogram gWifiStatusHist;
TimingHistogram gNtpConfigHist;
TimingHistogram gBlynkConnectHist;
TimingHistogram gBlynkRunHist;
TimingHistogram gBlynkWriteHist;

bool credentialsUsable(bool requireBlynkToken) {
    if (ORANGE_SORTER_HAS_LOCAL_SECRETS == 0) {
        Serial.println("BLOCKED: Secrets.hpp absent (compile-only placeholder active).");
        return false;
    }
    if (isPlaceholderCredential(orange_sorter::secrets::kWifiSsid)) {
        Serial.println("BLOCKED: WiFi SSID is placeholder/empty.");
        return false;
    }
    if (orange_sorter::secrets::kWifiPassword != nullptr &&
        orange_sorter::secrets::kWifiPassword[0] != '\0' &&
        isPlaceholderCredential(orange_sorter::secrets::kWifiPassword)) {
        Serial.println("BLOCKED: WiFi password is still a placeholder string.");
        return false;
    }
    if (requireBlynkToken &&
        (isPlaceholderCredential(BLYNK_TEMPLATE_ID) || isPlaceholderCredential(BLYNK_AUTH_TOKEN))) {
        Serial.println("BLOCKED: Blynk credentials are placeholder/empty.");
        return false;
    }
    return true;
}

void printHistogram(const char* name, const TimingHistogram& hist) {
    Serial.printf(
        "HIST,%s,count=%lu,dropped=%lu,min_us=%lu,p50_us=%lu,p95_us=%lu,p99_us=%lu,max_us=%lu,mean_us=%lu\n",
        name,
        static_cast<unsigned long>(hist.totalCount()),
        static_cast<unsigned long>(hist.droppedCount()),
        static_cast<unsigned long>(hist.minUs()),
        static_cast<unsigned long>(hist.percentileUs(50u)),
        static_cast<unsigned long>(hist.percentileUs(95u)),
        static_cast<unsigned long>(hist.percentileUs(99u)),
        static_cast<unsigned long>(hist.maxUs()),
        static_cast<unsigned long>(hist.meanUs())
    );
}

void printMemoryAndStatus() {
    const uint32_t freeHeap = ESP.getFreeHeap();
    const uint32_t minFreeHeap = ESP.getMinFreeHeap();
    const uint32_t maxAlloc = ESP.getMaxAllocHeap();
    // Locked ESP-IDF Xtensa FreeRTOS port uses StackType_t = uint8_t (1 byte), so HWM is in bytes.
    static_assert(sizeof(StackType_t) == 1u, "Expected 1-byte StackType_t on ESP32 FreeRTOS");
    const UBaseType_t stackHwmBytes = uxTaskGetStackHighWaterMark(nullptr);
    Serial.printf(
        "MEM,free_heap=%lu,min_free_heap=%lu,max_alloc=%lu,loop_stack_hwm_bytes=%lu\n",
        static_cast<unsigned long>(freeHeap),
        static_cast<unsigned long>(minFreeHeap),
        static_cast<unsigned long>(maxAlloc),
        static_cast<unsigned long>(stackHwmBytes * sizeof(StackType_t))
    );
    Serial.printf(
        "STATUS,wifi=%d,ip=%s,sntp=%d,blynk_connected=%u,blynk_invalid_tok=%u,v4_rx=%lu,v4_val=%ld\n",
        static_cast<int>(WiFi.status()),
        WiFi.localIP().toString().c_str(),
        static_cast<int>(sntp_get_sync_status()),
        gBlynk.connected() ? 1u : 0u,
        gBlynk.isTokenInvalid() ? 1u : 0u,
        static_cast<unsigned long>(gV4CallbackCount),
        static_cast<long>(gLastV4Value)
    );
}

void runWifiProbe() {
    if (!credentialsUsable(false)) {
        return;
    }
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);
    const uint32_t t0 = micros();
    if (orange_sorter::secrets::kWifiPassword != nullptr &&
        orange_sorter::secrets::kWifiPassword[0] != '\0') {
        WiFi.begin(orange_sorter::secrets::kWifiSsid, orange_sorter::secrets::kWifiPassword);
    } else {
        WiFi.begin(orange_sorter::secrets::kWifiSsid);
    }
    const uint32_t dtBegin = elapsedMicros(t0, micros());
    gWifiBeginHist.record(dtBegin);

    for (uint8_t i = 0u; i < 32u; ++i) {
        const uint32_t s0 = micros();
        volatile wl_status_t st = WiFi.status();
        (void)st;
        gWifiStatusHist.record(elapsedMicros(s0, micros()));
        delay(5);
    }
    printHistogram("wifi_begin", gWifiBeginHist);
    printHistogram("wifi_status", gWifiStatusHist);
    printMemoryAndStatus();
}

void runNtpProbe() {
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("NTP_SKIPPED: WiFi not connected.");
        return;
    }
    const uint32_t t0 = micros();
    configTime(BlynkRuntimeConfig::kNtpGmtOffsetSec,
               BlynkRuntimeConfig::kNtpDaylightOffsetSec,
               BlynkRuntimeConfig::kNtpServerPrimary,
               BlynkRuntimeConfig::kNtpServerBackup);
    gNtpConfigHist.record(elapsedMicros(t0, micros()));
    printHistogram("ntp_configTime", gNtpConfigHist);
    printMemoryAndStatus();
}

void runBlynkConnectProbe() {
    if (!credentialsUsable(true)) {
        return;
    }
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("BLYNK_SKIPPED: WiFi not connected.");
        return;
    }
    Serial.println("NOTE: Using isolated test Blynk device only; Alt-B2 TLS config + bounded connect.");
    gBlynk.config(BLYNK_AUTH_TOKEN, BLYNK_DEFAULT_DOMAIN, BLYNK_DEFAULT_PORT_SSL, BLYNK_DEFAULT_ROOT_CA);
    const uint32_t t0 = micros();
    const bool ok = gBlynk.connectBounded(kBoundedBlynkConnectTimeoutMs);
    const uint32_t dt = elapsedMicros(t0, micros());
    gBlynkConnectHist.record(dt);
    Serial.printf("BLYNK_CONNECT,ok=%u,elapsed_us=%lu,invalid_tok=%u\n",
                  ok ? 1u : 0u,
                  static_cast<unsigned long>(dt),
                  gBlynk.isTokenInvalid() ? 1u : 0u);
    printHistogram("blynk_connect", gBlynkConnectHist);
    printMemoryAndStatus();
}

void runBlynkRunSamples() {
    if (!gBlynk.connected()) {
        Serial.println("BLYNK_RUN_SKIPPED: Blynk not connected.");
        return;
    }
    gBlynkRunHist.reset();
    for (uint32_t i = 0u; i < kRunSampleCount; ++i) {
        const uint32_t t0 = micros();
        gBlynk.run();
        gBlynkRunHist.record(elapsedMicros(t0, micros()));
        delay(4);
    }
    printHistogram("blynk_run", gBlynkRunHist);
    printMemoryAndStatus();
}

void runBlynkWriteSamples() {
    if (!gBlynk.connected()) {
        Serial.println("BLYNK_WRITE_SKIPPED: Blynk not connected.");
        return;
    }
    gBlynkWriteHist.reset();
    for (uint32_t i = 0u; i < kWriteSampleCount; ++i) {
        const uint32_t t0 = micros();
        gBlynk.virtualWrite(BlynkPins::kSystemStatus, "TIMING_FIXTURE_PROBE");
        gBlynkWriteHist.record(elapsedMicros(t0, micros()));
        delay(kRateLimitMs);
    }
    printHistogram("blynk_virtualWrite", gBlynkWriteHist);
    printMemoryAndStatus();
}

void runDisconnect() {
    gBlynk.disconnect();
    WiFi.disconnect(false, false);
    Serial.println("DISCONNECTED: Blynk & WiFi disconnected cleanly.");
    printMemoryAndStatus();
}

void printHelp() {
    Serial.println("timing_14_blynk DISARMED (zero actuators, isolated test device only):");
    Serial.println("  w = timed WiFi.begin() + 32x WiFi.status()");
    Serial.println("  n = timed configTime() (NTP)");
    Serial.println("  c = timed Blynk.config() + bounded Blynk.connect(2500ms)");
    Serial.println("  r = 100x timed Blynk.run() @ 4ms cadence");
    Serial.println("  v = 15x timed rate-limited Blynk.virtualWrite(V7) @ 100ms");
    Serial.println("  s = print all histograms & status");
    Serial.println("  h = print heap & stack high-water mark");
    Serial.println("  d = disconnect Blynk & WiFi");
}

}  // namespace

BLYNK_WRITE(V4) {
    gLastV4Value = param.asInt();
    gV4CallbackCount = gV4CallbackCount + 1u;
}

void setup() {
    // Safety: keep both servo PWM pins high-impedance inputs (zero unintended PWM).
    pinMode(Pins::kServoGateS1Pwm, INPUT);
    pinMode(Pins::kServoGuideS2Pwm, INPUT);
    Serial.begin(SystemConfig::kSerialBaudRate);
    delay(150);
    printHelp();
    printMemoryAndStatus();
}

void loop() {
    if (Serial.available() > 0) {
        const int ch = Serial.read();
        switch (ch) {
            case 'w': case 'W': runWifiProbe(); break;
            case 'n': case 'N': runNtpProbe(); break;
            case 'c': case 'C': runBlynkConnectProbe(); break;
            case 'r': case 'R': runBlynkRunSamples(); break;
            case 'v': case 'V': runBlynkWriteSamples(); break;
            case 'h': case 'H': printMemoryAndStatus(); break;
            case 'd': case 'D': runDisconnect(); break;
            case 's': case 'S':
                printHistogram("wifi_begin", gWifiBeginHist);
                printHistogram("wifi_status", gWifiStatusHist);
                printHistogram("ntp_configTime", gNtpConfigHist);
                printHistogram("blynk_connect", gBlynkConnectHist);
                printHistogram("blynk_run", gBlynkRunHist);
                printHistogram("blynk_virtualWrite", gBlynkWriteHist);
                printMemoryAndStatus();
                break;
            case '?': printHelp(); break;
            default: break;
        }
    }
    delay(2);
}
