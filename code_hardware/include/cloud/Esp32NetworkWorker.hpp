#pragma once

#include <cstdint>
#include <cstring>

#include "cloud/NetworkWorkerBridge.hpp"
#include "config/BlynkConfig.hpp"

namespace orange_sorter::cloud {

// Pure-C++ zero-heap credential placeholder guard shared by Core-0 worker & production main.cpp.
// Empty passwords remain permitted for open WiFi networks (e.g., Wokwi-GUEST); non-empty strings
// containing "REPLACE_ME" or "REPLACE_WITH_" are always rejected fail-closed.
inline bool isPlaceholderNetworkSecret(const char* value, bool allowEmpty = false) {
    if (value == nullptr || value[0] == '\0') {
        return !allowEmpty;
    }
    return std::strstr(value, "REPLACE_ME") != nullptr ||
           std::strstr(value, "REPLACE_WITH_") != nullptr;
}

// Pure-C++ zero-heap retained-command & sequence tracker for incoming BLYNK_WRITE(V4) callbacks.
// Guarantees:
// 1. Any V4 callback firing while connect() is still active (connecting == true) or before
//    BLYNK_CONNECTED() fires is unconditionally tagged retained = true.
// 2. Callbacks within retainedWindowMs of connect are tagged retained = true.
// 3. Once elapsed, retainedWindowElapsed latches true permanently for the session
//    (immune to 49.7-day uint32_t millis() rollover).
// 4. commandSeq never emits 0u across UINT32_MAX wraparound.
struct BlynkIncomingV4Tracker {
    bool connecting = false;
    bool hasConnectedStamp = false;
    bool retainedWindowElapsed = false;
    uint32_t connectedAtMs = 0u;
    uint32_t nextSeq = 1u;

    void onConnectStart(uint32_t nowMs) {
        connecting = true;
        hasConnectedStamp = false;
        retainedWindowElapsed = false;
        connectedAtMs = nowMs;
    }

    void onConnectedCallback(uint32_t nowMs) {
        connectedAtMs = nowMs;
        hasConnectedStamp = true;
        retainedWindowElapsed = false;
    }

    void onConnectFinished(bool connected, uint32_t nowMs) {
        connecting = false;
        if (connected) {
            if (!hasConnectedStamp) {
                connectedAtMs = nowMs;
                hasConnectedStamp = true;
                retainedWindowElapsed = false;
            }
        } else {
            hasConnectedStamp = false;
            retainedWindowElapsed = false;
        }
    }

    void onDisconnect() {
        connecting = false;
        hasConnectedStamp = false;
        retainedWindowElapsed = false;
    }

    BlynkIncomingCommand makeCommand(int32_t intValue, uint32_t nowMs, uint32_t retainedWindowMs) {
        BlynkIncomingCommand cmd{};
        cmd.vpin = config::BlynkPins::kAutoMode;
        cmd.intValue = intValue;
        cmd.sessionId = 0u;
        uint32_t seq = nextSeq++;
        if (seq == 0u) {
            seq = nextSeq++;
        }
        cmd.commandSeq = seq;
        if (connecting || !hasConnectedStamp) {
            cmd.retained = true;
        } else {
            if (!retainedWindowElapsed &&
                static_cast<uint32_t>(nowMs - connectedAtMs) >= retainedWindowMs) {
                retainedWindowElapsed = true;
            }
            cmd.retained = !retainedWindowElapsed;
        }
        return cmd;
    }
};

// Read-only Core-0 Blynk connect duration & budget audit metrics (N-04).
// Distinguishes per-phase vendor caps (TCP 2 s, TLS 2 s, login 2 s, outer loop 4.5 s) from actual
// synchronous connect wall time (which includes lwIP synchronous DNS outside socket timeouts).
struct WorkerConnectAudit {
    uint32_t connectAttempts = 0u;
    uint32_t lastConnectDurationMs = 0u;
    uint32_t maxConnectDurationMs = 0u;
    uint32_t loopBudgetExceededCount = 0u;
};

// Dedicated single static FreeRTOS Core-0 network worker (Alt-B3 + Alt-B2).
// Ownership & security boundaries:
// - Runs EXCLUSIVELY on Core 0 (priority 1, static stack 6,144 B, zero task-creation heap).
// - Owns WiFi, NTP/SNTP, and TLS-only BlynkSimpleEsp32_SSL transport exclusively
//   (useTls == false is rejected fail-closed; certificate & hostname verification stay enabled).
// - NEVER touches Wire (I2C), HC-SR04, LEDC servos, Display, or OrangeSorter FSM.
// - Core 1 communicates ONLY via lock-free SPSC rings inside NetworkWorkerBridge.
// - N-04 timeout semantics: kBlynkSocketTimeoutMs (2 s), kBlynkTlsHandshakeTimeoutSec (2 s),
//   BLYNK_TIMEOUT_MS (2 s login), and kBlynkConnectLoopBudgetMs (4.5 s outer poll loop) bound
//   per-phase socket/TLS/login stalls, whereas Network.hostByName() DNS lookup in locked
//   Arduino-ESP32/lwIP is synchronous on Core 0 (Core-1 local sorting remains unaffected).
class Esp32NetworkWorker {
public:
    static constexpr uint32_t kStaticStackBytes = 6144u;
    static constexpr uint32_t kBlynkConnectLoopBudgetMs = 4500u;
    static constexpr uint32_t kBlynkConnectTimeoutMs = kBlynkConnectLoopBudgetMs;
    static constexpr uint32_t kBlynkSocketTimeoutMs = 2000u;
    static constexpr uint32_t kBlynkTlsHandshakeTimeoutSec = 2u;
    static constexpr uint32_t kRetainedCommandWindowMs = 1500u;
    static_assert(kBlynkConnectLoopBudgetMs > kBlynkSocketTimeoutMs,
                  "Outer Blynk connect loop budget must exceed TCP/socket timeout");
    static_assert(kBlynkConnectLoopBudgetMs > kBlynkTlsHandshakeTimeoutSec * 1000u,
                  "Outer Blynk connect loop budget must exceed TLS handshake timeout");

    Esp32NetworkWorker() = default;
    Esp32NetworkWorker(const Esp32NetworkWorker&) = delete;
    Esp32NetworkWorker& operator=(const Esp32NetworkWorker&) = delete;

    // Starts the single static FreeRTOS worker task pinned to Core 0.
    // Returns false if already started or bridge is null.
    bool start(NetworkWorkerBridge& bridge);

    bool isRunning() const { return started_; }
    static bool hasLocalSecretsCompiled();
    static WorkerConnectAudit connectAudit();

private:
    bool started_ = false;
};

}  // namespace orange_sorter::cloud
