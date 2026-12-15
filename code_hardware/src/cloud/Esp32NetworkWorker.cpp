#include "cloud/Esp32NetworkWorker.hpp"

#if defined(ARDUINO) || defined(ESP_PLATFORM)

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#if __has_include("config/Secrets.hpp")
#include "config/Secrets.hpp"
#define ORANGE_SORTER_WORKER_HAS_SECRETS 1
#else
#include "config/Secrets.hpp.example"
#define ORANGE_SORTER_WORKER_HAS_SECRETS 0
#endif

// C-04 / Alt-B2 hardening (without editing locked vendor headers):
// - BLYNK_RUN_YIELD() yields >= 1 tick via vTaskDelay(1) so Core-0 IDLE0 TWDT never starves.
// - BLYNK_TIMEOUT_MS bounds client socket I/O and login timeout.
// - NO_GLOBAL_BLYNK disables BlynkSimpleEsp32_SSL.h's hardcoded 30s handshake global client so we
//   instantiate BoundedWiFiClientSecure + BoundedBlynkWifi with verified CA + hostname checking.
#define BLYNK_NO_DEFAULT_BANNER
#define BLYNK_TIMEOUT_MS 2000UL
#define BLYNK_RUN_YIELD() vTaskDelay(pdMS_TO_TICKS(1))
#define NO_GLOBAL_BLYNK
#include <BlynkSimpleEsp32_SSL.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <lwip/tcpip.h>
#include <sys/time.h>
#include <time.h>

#include <atomic>
#include <cstring>

#include "config/BlynkConfig.hpp"

// Raw lwIP ABI (lwip/apps/sntp.h). This header and esp_sntp.h declare conflicting
// compatibility adapters, so declare only the raw functions needed under the core lock.
extern "C" void sntp_stop(void);
extern "C" void sntp_setserver(u8_t idx, const ip_addr_t* addr);

namespace orange_sorter::cloud {
namespace {

// Preserves NetworkClientSecure CA certificate + hostname verification (NEVER calls setInsecure()),
// while replacing ESP32 Arduino Core 3.x's 30 s NetworkClient::_timeout AND BlynkSimpleEsp32_SSL.h's
// hardcoded 30 s handshake timeout with bounded 2 s TCP/socket/TLS caps (C-04 / I2-01).
class BoundedWiFiClientSecure : public WiFiClientSecure {
public:
    BoundedWiFiClientSecure() {
        applyBoundedTimeouts();
    }

    void setHandshakeTimeout(unsigned long /*ignoredVendor30s*/) {
        applyBoundedTimeouts();
    }

private:
    void applyBoundedTimeouts() {
        // NetworkClient::setConnectionTimeout() mutates NetworkClient::_timeout (TCP connect select,
        // SO_RCVTIMEO, SO_SNDTIMEO, ssl_client->socket_timeout); Stream::setTimeout() bounds readBytes().
        WiFiClientSecure::setConnectionTimeout(Esp32NetworkWorker::kBlynkSocketTimeoutMs);
        WiFiClientSecure::setTimeout(Esp32NetworkWorker::kBlynkSocketTimeoutMs);
        WiFiClientSecure::setHandshakeTimeout(Esp32NetworkWorker::kBlynkTlsHandshakeTimeoutSec);
    }
};

using BoundedBlynkTransport = BlynkArduinoClientSecure<BoundedWiFiClientSecure>;

class BoundedBlynkWifi : public BlynkWifi<BoundedBlynkTransport> {
    using Base = BlynkProtocol<BoundedBlynkTransport>;
public:
    explicit BoundedBlynkWifi(BoundedBlynkTransport& transp)
        : BlynkWifi<BoundedBlynkTransport>(transp) {}

    // Outer Core-0 connect poll loop with per-phase vendor socket/TLS/login timeouts (N-04):
    // - Yields via vTaskDelay(1) on every iteration so Core-0 IDLE0 TWDT never starves.
    // - Exits immediately on TOKEN_INVALID, WiFi drop, or fast TCP/DNS/TLS failure.
    // - Re-checks elapsed wall time AFTER this->run() so a synchronous DNS/TCP/TLS overrun
    //   beyond loopBudgetMs is explicitly detected, disconnected, and never reported as within budget.
    bool connectBounded(uint32_t loopBudgetMs, uint32_t& outElapsedMs, bool& outExceededBudget) {
        outElapsedMs = 0u;
        outExceededBudget = false;
        this->conn.disconnect();
        this->state = Base::CONNECTING;
        // Advance >= 1 ms after config() so (millis() - lastLogin > 5000UL) fires on first run()
        // and IDLE0 gets a clean scheduling slice before TLS handshake starts.
        vTaskDelay(pdMS_TO_TICKS(1));
        const uint32_t started = millis();
        while (this->state == Base::CONNECTING &&
               static_cast<uint32_t>(millis() - started) < loopBudgetMs) {
            if (WiFi.status() != WL_CONNECTED) {
                break;
            }
            const bool stepOk = this->run();
            outElapsedMs = static_cast<uint32_t>(millis() - started);
            if (outElapsedMs >= loopBudgetMs) {
                outExceededBudget = true;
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
        outElapsedMs = static_cast<uint32_t>(millis() - started);
        if (outElapsedMs >= loopBudgetMs) {
            outExceededBudget = true;
        }
        if (outExceededBudget || this->state != Base::CONNECTED) {
            this->conn.disconnect();
            this->state = Base::DISCONNECTED;
            return false;
        }
        return true;
    }
};

BoundedWiFiClientSecure gSecureClient;
BoundedBlynkTransport gBlynkTransport(gSecureClient);
BoundedBlynkWifi gBlynk(gBlynkTransport);

struct Esp32BackendState {
    NetworkWorkerBridge* bridge = nullptr;
    bool wifiStarted = false;
    bool ntpStarted = false;
    bool ntpTransportActive = false;
    bool ntpSyncedThisSession = false;
    uint32_t ntpSyncSeq = 0u;
    bool lastSntpCompleted = false;
    char ntpPrimary[kMaxNtpServerLen + 1u] = {};
    char ntpBackup[kMaxNtpServerLen + 1u] = {};

    bool blynkConfigured = false;
    bool blynkConnectRequested = false;
    bool blynkConnected = false;
    bool blynkTokenInvalid = false;
    uint32_t activeBlynkSessionId = 0u;
    BlynkIncomingV4Tracker v4Tracker{};

    char authToken[kMaxBlynkAuthTokenLen + 1u] = {};
    char host[kMaxBlynkHostLen + 1u] = {};
    uint16_t port = kDefaultBlynkPort;
};

Esp32BackendState gBackend{};
std::atomic<uint32_t> gConnectAttempts{0u};
std::atomic<uint32_t> gLastConnectDurationMs{0u};
std::atomic<uint32_t> gMaxConnectDurationMs{0u};
std::atomic<uint32_t> gConnectBudgetExceeded{0u};
StaticTask_t gWorkerTcb{};
// ESP-IDF's Xtensa port uses byte-sized stack elements and takes depth in bytes.
static_assert(sizeof(StackType_t) == 1u, "Recheck the ESP-IDF task stack ABI");
alignas(portBYTE_ALIGNMENT) StackType_t gWorkerStack[Esp32NetworkWorker::kStaticStackBytes]{};
TaskHandle_t gWorkerHandle = nullptr;

bool backendWifiBegin(void* ctx, const char* ssid, const char* pass, uint8_t channel) {
    auto& st = *static_cast<Esp32BackendState*>(ctx);
    if (isPlaceholderNetworkSecret(ssid, false) ||
        isPlaceholderNetworkSecret(pass, true)) {
        st.wifiStarted = false;
        return false;
    }
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);
    const char* pw = (pass != nullptr && pass[0] != '\0') ? pass : nullptr;
    if (channel >= 1u && channel <= 13u) {
        WiFi.begin(ssid, pw, static_cast<int32_t>(channel));
    } else if (pw != nullptr) {
        WiFi.begin(ssid, pw);
    } else {
        WiFi.begin(ssid);
    }
    st.wifiStarted = true;
    return true;
}

void backendWifiAbort(void* ctx) {
    auto& st = *static_cast<Esp32BackendState*>(ctx);
    st.wifiStarted = false;
    WiFi.disconnect(false, false);
}

WifiTransportStatus backendWifiPoll(void* ctx, uint32_t& outIpv4) {
    const auto& st = *static_cast<const Esp32BackendState*>(ctx);
    outIpv4 = 0u;
    if (!st.wifiStarted) {
        return WifiTransportStatus::Disconnected;
    }
    const wl_status_t ws = WiFi.status();
    switch (ws) {
        case WL_CONNECTED: {
            const IPAddress ip = WiFi.localIP();
            outIpv4 = (static_cast<uint32_t>(ip[0]) << 24) |
                      (static_cast<uint32_t>(ip[1]) << 16) |
                      (static_cast<uint32_t>(ip[2]) << 8) |
                      static_cast<uint32_t>(ip[3]);
            return WifiTransportStatus::Connected;
        }
        case WL_NO_SSID_AVAIL:
            return WifiTransportStatus::NoApFound;
        case WL_CONNECT_FAILED:
            return WifiTransportStatus::ConnectFailed;
        case WL_IDLE_STATUS:
        case WL_DISCONNECTED:
            return WifiTransportStatus::InProgress;
        default:
            return WifiTransportStatus::Disconnected;
    }
}

bool stopNtpTransport(Esp32BackendState& st) {
    st.ntpStarted = false;
    st.ntpSyncedThisSession = false;
    st.lastSntpCompleted = false;
    if (!st.ntpTransportActive) {
        return true;
    }
    // esp_sntp_stop() queues its work. The synchronous callback runs with lwIP core access
    // and returns only after the old timers and UDP PCB have been stopped.
    if (tcpip_callback_wait([](void*) {
            sntp_stop();
            // The vendor clears both the borrowed name and any resolved IP when addr is null.
            sntp_setserver(0u, nullptr);
            sntp_setserver(1u, nullptr);
            sntp_setserver(2u, nullptr);
            sntp_set_sync_status(SNTP_SYNC_STATUS_RESET);
        }, nullptr) != ERR_OK) {
        return false;
    }
    st.ntpTransportActive = false;
    return true;
}

bool backendNtpStart(void* ctx,
                     const char* primary,
                     const char* backup,
                     int32_t utcOffsetSec,
                     int32_t daylightOffsetSec) {
    auto& st = *static_cast<Esp32BackendState*>(ctx);
    if (!stopNtpTransport(st) || WiFi.status() != WL_CONNECTED ||
        primary == nullptr || primary[0] == '\0') {
        return false;
    }
    const std::size_t primaryLength = std::strlen(primary);
    const std::size_t backupLength = backup != nullptr ? std::strlen(backup) : 0u;
    if (primaryLength > kMaxNtpServerLen || backupLength > kMaxNtpServerLen) {
        return false;
    }
    // Arduino forwards these pointers to lwIP, which may look up either hostname later.
    std::memcpy(st.ntpPrimary, primary, primaryLength + 1u);
    const char* srv2 = nullptr;
    if (backupLength != 0u) {
        std::memcpy(st.ntpBackup, backup, backupLength + 1u);
        srv2 = st.ntpBackup;
    }
    // Clear any stale SNTP completion flag so warm-RTC soft restarts cannot fake NTP sync.
    sntp_set_sync_status(SNTP_SYNC_STATUS_RESET);
    configTime(utcOffsetSec, daylightOffsetSec, st.ntpPrimary, srv2);
    st.ntpTransportActive = true;
    st.ntpStarted = true;
    return true;
}

void backendNtpStop(void* ctx) {
    auto& st = *static_cast<Esp32BackendState*>(ctx);
    (void)stopNtpTransport(st);
}

bool backendNtpPollCapturedEpoch(void* ctx, NtpEpochSample& outSample, uint32_t& outSyncSeq) {
    auto& st = *static_cast<Esp32BackendState*>(ctx);
    outSample = {};
    if (!st.ntpStarted) {
        return false;
    }
    const sntp_sync_status_t syncState = sntp_get_sync_status();
    if (syncState == SNTP_SYNC_STATUS_COMPLETED) {
        st.ntpSyncedThisSession = true;
        if (!st.lastSntpCompleted) {
            ++st.ntpSyncSeq;
            if (st.ntpSyncSeq == 0u) {
                st.ntpSyncSeq = 1u;
            }
            st.lastSntpCompleted = true;
        }
    } else {
        st.lastSntpCompleted = false;
    }
    if (!st.ntpSyncedThisSession) {
        return false;
    }
    // N-06: Pair wall-clock gettimeofday(&tv) directly with monotonic millis() capture instant
    // and sub-second milliseconds so queue/worker latency never biases the Core-1 NTP anchor.
    timeval tv{};
    gettimeofday(&tv, nullptr);
    const uint32_t capturedAtMs = millis();
    const int64_t epoch = static_cast<int64_t>(tv.tv_sec);
    if (!isValidEpochUtcSec(epoch)) {
        return false;
    }
    const uint16_t fracMs = (tv.tv_usec >= 0 && tv.tv_usec < 1'000'000L)
                                ? static_cast<uint16_t>(tv.tv_usec / 1000L)
                                : 0u;
    outSample = {epoch, capturedAtMs, fracMs};
    outSyncSeq = st.ntpSyncSeq;
    return true;
}

bool backendNtpPollEpoch(void* ctx, int64_t& outEpochUtcSec, uint32_t& outSyncSeq) {
    NtpEpochSample sample{};
    if (!backendNtpPollCapturedEpoch(ctx, sample, outSyncSeq)) {
        return false;
    }
    outEpochUtcSec = sample.utcEpochSec;
    return true;
}

bool backendBlynkConnect(void* ctx,
                         const char* templateId,
                         const char* authToken,
                         const char* host,
                         uint16_t port,
                         bool useTls) {
    auto& st = *static_cast<Esp32BackendState*>(ctx);
    // Security policy (I-08): ESP32 Core-0 network adapter is strictly TLS-only; reject plaintext fail-closed.
    if (!useTls ||
        isPlaceholderNetworkSecret(templateId, false) ||
        isPlaceholderNetworkSecret(authToken, false) ||
        WiFi.status() != WL_CONNECTED) {
        st.blynkConnectRequested = false;
        st.blynkConnected = false;
        st.v4Tracker.onDisconnect();
        return false;
    }
    const std::size_t tokLen = std::strlen(authToken);
    const std::size_t tokCopy = tokLen < kMaxBlynkAuthTokenLen ? tokLen : kMaxBlynkAuthTokenLen;
    std::memcpy(st.authToken, authToken, tokCopy);
    st.authToken[tokCopy] = '\0';

    const char* useHost = (host != nullptr && host[0] != '\0') ? host : BLYNK_DEFAULT_DOMAIN;
    const std::size_t hostLen = std::strlen(useHost);
    const std::size_t hostCopy = hostLen < kMaxBlynkHostLen ? hostLen : kMaxBlynkHostLen;
    std::memcpy(st.host, useHost, hostCopy);
    st.host[hostCopy] = '\0';
    st.port = (port != 0u) ? port : BLYNK_DEFAULT_PORT_SSL;

    gBlynk.config(st.authToken, st.host, st.port, BLYNK_DEFAULT_ROOT_CA);
    st.blynkConfigured = true;
    st.blynkConnectRequested = true;
    st.blynkTokenInvalid = false;

    // Pre-arm retained-V4 tracker BEFORE connectBounded() so any server-pushed BLYNK_WRITE(V4)
    // dispatched inside connect()->run()->processInput() is unconditionally tagged retained=true.
    st.v4Tracker.onConnectStart(millis());
    uint32_t elapsedMs = 0u;
    bool exceededBudget = false;
    const bool ok = gBlynk.connectBounded(
        Esp32NetworkWorker::kBlynkConnectLoopBudgetMs, elapsedMs, exceededBudget);
    gConnectAttempts.fetch_add(1u, std::memory_order_relaxed);
    gLastConnectDurationMs.store(elapsedMs, std::memory_order_release);
    uint32_t prevMax = gMaxConnectDurationMs.load(std::memory_order_relaxed);
    if (elapsedMs > prevMax) {
        gMaxConnectDurationMs.store(elapsedMs, std::memory_order_release);
    }
    if (exceededBudget) {
        gConnectBudgetExceeded.fetch_add(1u, std::memory_order_relaxed);
    }
    st.blynkConnected = ok && gBlynk.connected();
    st.blynkTokenInvalid = gBlynk.isTokenInvalid();
    st.v4Tracker.onConnectFinished(st.blynkConnected, millis());
    if (st.blynkConnected) {
        ++st.activeBlynkSessionId;
        if (st.activeBlynkSessionId == 0u) {
            st.activeBlynkSessionId = 1u;
        }
    }
    return ok;
}

void backendBlynkAbort(void* ctx) {
    auto& st = *static_cast<Esp32BackendState*>(ctx);
    st.blynkConnectRequested = false;
    st.blynkConnected = false;
    st.v4Tracker.onDisconnect();
    if (st.blynkConfigured) {
        gBlynk.disconnect();
    }
}

BlynkTransportStatus backendBlynkPoll(void* ctx) {
    auto& st = *static_cast<Esp32BackendState*>(ctx);
    if (!st.blynkConnectRequested) {
        return BlynkTransportStatus::Disconnected;
    }
    if (st.blynkTokenInvalid || gBlynk.isTokenInvalid()) {
        st.blynkTokenInvalid = true;
        st.blynkConnected = false;
        st.v4Tracker.onDisconnect();
        return BlynkTransportStatus::InvalidToken;
    }
    if (WiFi.status() != WL_CONNECTED) {
        st.blynkConnected = false;
        st.v4Tracker.onDisconnect();
        return BlynkTransportStatus::Disconnected;
    }
    if (st.blynkConnected && gBlynk.connected()) {
        gBlynk.run();
        if (gBlynk.connected()) {
            return BlynkTransportStatus::Connected;
        }
    }
    st.blynkConnected = false;
    st.v4Tracker.onDisconnect();
    return BlynkTransportStatus::ConnectFailed;
}

bool backendBlynkWritePin(void* ctx, const BlynkPinWrite& w) {
    const auto& st = *static_cast<const Esp32BackendState*>(ctx);
    if (!st.blynkConnected || !gBlynk.connected()) {
        return false;
    }
    switch (w.kind) {
        case BlynkValueKind::Int32:
            gBlynk.virtualWrite(w.vpin, static_cast<long>(w.intValue));
            return true;
        case BlynkValueKind::Double:
            gBlynk.virtualWrite(w.vpin, w.doubleValue);
            return true;
        case BlynkValueKind::String:
            gBlynk.virtualWrite(w.vpin, w.stringValue);
            return true;
        default:
            return false;
    }
}

void backendSampleMetrics(void* /*ctx*/,
                          uint32_t& outFreeHeap,
                          uint32_t& outMinFreeHeap,
                          uint32_t& outStackHwmBytes) {
    outFreeHeap = ESP.getFreeHeap();
    outMinFreeHeap = ESP.getMinFreeHeap();
    outStackHwmBytes = static_cast<uint32_t>(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t));
}

void workerTaskEntry(void* /*param*/) {
    WorkerBackendPort port{
        &gBackend,
        &backendWifiBegin,
        &backendWifiAbort,
        &backendWifiPoll,
        &backendNtpStart,
        &backendNtpStop,
        &backendNtpPollEpoch,
        &backendBlynkConnect,
        &backendBlynkAbort,
        &backendBlynkPoll,
        &backendBlynkWritePin,
        &backendSampleMetrics,
        &backendNtpPollCapturedEpoch,
    };

    uint32_t lastOpUs = 0u;
    for (;;) {
        const uint32_t t0 = micros();
        if (gBackend.bridge != nullptr) {
            gBackend.bridge->stepWorker(port, millis(), lastOpUs);
            lastOpUs = static_cast<uint32_t>(micros() - t0);
        }
        // Yield politely to Core-0 WiFi/LWIP/IDLE tasks so Task WDT never trips.
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

}  // namespace

bool Esp32NetworkWorker::start(NetworkWorkerBridge& bridge) {
    if (started_ || gWorkerHandle != nullptr) {
        return false;
    }
    gBackend = Esp32BackendState{};
    gBackend.bridge = &bridge;
    gWorkerHandle = xTaskCreateStaticPinnedToCore(
        &workerTaskEntry,
        "os_net_c0",
        sizeof(gWorkerStack),
        nullptr,
        1u,
        gWorkerStack,
        &gWorkerTcb,
        0  // Pinned strictly to Core 0 (Core 1 reserved for local sorting)
    );
    started_ = (gWorkerHandle != nullptr);
    return started_;
}

bool Esp32NetworkWorker::hasLocalSecretsCompiled() {
    return ORANGE_SORTER_WORKER_HAS_SECRETS != 0;
}

WorkerConnectAudit Esp32NetworkWorker::connectAudit() {
    WorkerConnectAudit a{};
    a.connectAttempts = gConnectAttempts.load(std::memory_order_acquire);
    a.lastConnectDurationMs = gLastConnectDurationMs.load(std::memory_order_acquire);
    a.maxConnectDurationMs = gMaxConnectDurationMs.load(std::memory_order_acquire);
    a.loopBudgetExceededCount = gConnectBudgetExceeded.load(std::memory_order_acquire);
    return a;
}

}  // namespace orange_sorter::cloud

BLYNK_CONNECTED() {
    orange_sorter::cloud::gBackend.v4Tracker.onConnectedCallback(millis());
}

BLYNK_WRITE(V4) {
    using namespace orange_sorter::cloud;
    if (gBackend.bridge == nullptr) {
        return;
    }
    const BlynkIncomingCommand cmd = gBackend.v4Tracker.makeCommand(
        param.asInt(),
        millis(),
        Esp32NetworkWorker::kRetainedCommandWindowMs
    );
    (void)gBackend.bridge->pushIncomingRemoteCommand(cmd);
}

#else

namespace orange_sorter::cloud {

bool Esp32NetworkWorker::start(NetworkWorkerBridge& /*bridge*/) { return false; }
bool Esp32NetworkWorker::hasLocalSecretsCompiled() { return false; }
WorkerConnectAudit Esp32NetworkWorker::connectAudit() { return {}; }

}  // namespace orange_sorter::cloud

#endif
