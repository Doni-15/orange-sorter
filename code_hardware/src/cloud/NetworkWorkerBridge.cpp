#include "cloud/NetworkWorkerBridge.hpp"

#include <cstring>

namespace orange_sorter::cloud {

void NetworkWorkerBridge::copyBounded(char* dst, std::size_t dstSize, const char* src) {
    if (dst == nullptr || dstSize == 0u) {
        return;
    }
    if (src == nullptr) {
        dst[0] = '\0';
        return;
    }
    const std::size_t len = std::strlen(src);
    const std::size_t copyLen = len < (dstSize - 1u) ? len : (dstSize - 1u);
    if (copyLen > 0u) {
        std::memcpy(dst, src, copyLen);
    }
    dst[copyLen] = '\0';
}

WifiTransportPort NetworkWorkerBridge::wifiPort() {
    return {this, &portWifiBegin, &portWifiAbort, &portWifiPoll, &portWifiReadIp};
}

NtpTransportPort NetworkWorkerBridge::ntpPort() {
    return {this, &portNtpStart, &portNtpStop, &portNtpPoll, &portNtpPollCaptured};
}

BlynkTransportPort NetworkWorkerBridge::blynkPort() {
    return {this, &portBlynkBegin, &portBlynkAbort, &portBlynkPoll, &portBlynkWritePin,
            &portBlynkPollCommand, &portBlynkPollUrgentPause,
            &portBlynkWritePinAsync, &portBlynkPollWriteOutcome};
}

void NetworkWorkerBridge::drainStatusQueueInternal(const uint32_t* optionalCore1NowMs) {
    const uint32_t curGen = generation_.load(std::memory_order_acquire);
    WorkerStatusSnapshot pkt{};
    // Bounded drain: never exceeds kStatusQueueCapacity entries per call.
    for (std::size_t i = 0u; i < kStatusQueueCapacity; ++i) {
        if (!statusToCore1_.tryPop(pkt)) {
            break;
        }
        if (pkt.generation != curGen) {
            ++staleStatusDiscardCount_;
            continue;
        }
        cachedStatus_ = pkt;
    }
    // Always reconcile heartbeat freshness against cachedStatus_ (even if port*Poll()
    // already drained statusToCore1_ earlier in this tick with optionalCore1NowMs == nullptr).
    if (optionalCore1NowMs != nullptr && cachedStatus_.heartbeat != 0u) {
        if (!hasHeartbeatBaseline_ || cachedStatus_.heartbeat != lastObservedHeartbeat_) {
            hasHeartbeatBaseline_ = true;
            lastObservedHeartbeat_ = cachedStatus_.heartbeat;
            lastHeartbeatObservedMs_ = *optionalCore1NowMs;
        }
    }
}

void NetworkWorkerBridge::drainWorkerStatus(uint32_t core1NowMs) {
    drainStatusQueueInternal(&core1NowMs);
}

bool NetworkWorkerBridge::requestWorkerReset() {
    uint32_t nextGen = generation_.load(std::memory_order_relaxed) + 1u;
    if (nextGen == 0u) {
        nextGen = 1u;
    }
    generation_.store(nextGen, std::memory_order_release);

    // Immediately invalidate Core-1 cached status so old worker snapshots are never reused.
    cachedStatus_ = WorkerStatusSnapshot{};
    cachedStatus_.generation = nextGen;

    WorkerControlCmd cmd{};
    cmd.kind = WorkerControlKind::ResetSession;
    cmd.generation = nextGen;
    if (!controlToWorker_.tryPush(cmd)) {
        ++controlDropFullCount_;
        return false;
    }
    return true;
}

void NetworkWorkerBridge::resetQuiescent() {
    controlToWorker_.resetQuiescent();
    telemetryToWorker_.resetQuiescent();
    statusToCore1_.resetQuiescent();
    remoteCmdToCore1_.resetQuiescent();
    writeResultToCore1_.resetQuiescent();
    pauseVersion_.store(0u, std::memory_order_relaxed);
    lastConsumedPauseVersion_ = 0u;
    lastWriteResult_ = {};
    lastPushedWriteGen_ = 0u;
    lastPushedWriteToken_ = 0u;

    generation_.store(1u, std::memory_order_release);
    workerRemoteCmdDropCount_.store(0u, std::memory_order_relaxed);
    workerStaleWriteDiscardCount_.store(0u, std::memory_order_relaxed);
    workerWritesSubmitted_.store(0u, std::memory_order_relaxed);
    workerWritesFailed_.store(0u, std::memory_order_relaxed);

    cachedStatus_ = WorkerStatusSnapshot{};
    cachedStatus_.generation = 1u;
    hasHeartbeatBaseline_ = false;
    lastObservedHeartbeat_ = 0u;
    lastHeartbeatObservedMs_ = 0u;
    controlDropFullCount_ = 0u;
    telemetryDropFullCount_ = 0u;
    staleStatusDiscardCount_ = 0u;
    staleRemoteCmdDiscardCount_ = 0u;

    workerGeneration_ = 1u;
    workerWifiAttemptId_ = 0u;
    workerNtpRequestId_ = 0u;
    workerBlynkAttemptId_ = 0u;
    workerHeartbeat_ = 0u;
    workerMaxOpUs_ = 0u;
}

bool NetworkWorkerBridge::isWorkerStalled(uint32_t core1NowMs, uint32_t stallTimeoutMs) const {
    if (!hasHeartbeatBaseline_ || stallTimeoutMs == 0u) {
        return false;
    }
    return static_cast<uint32_t>(core1NowMs - lastHeartbeatObservedMs_) >= stallTimeoutMs;
}

BridgeDiagnostics NetworkWorkerBridge::diagnostics() const {
    BridgeDiagnostics d{};
    d.generation = generation_.load(std::memory_order_acquire);
    d.controlDropFullCount = controlDropFullCount_;
    d.telemetryDropFullCount = telemetryDropFullCount_;
    d.remoteCmdDropFullCount = workerRemoteCmdDropCount_.load(std::memory_order_acquire);
    d.staleStatusDiscardCount = staleStatusDiscardCount_;
    d.staleWriteDiscardCount = workerStaleWriteDiscardCount_.load(std::memory_order_acquire);
    d.staleRemoteCmdDiscardCount = staleRemoteCmdDiscardCount_;
    d.workerWritesSubmitted = workerWritesSubmitted_.load(std::memory_order_acquire);
    d.workerWritesFailed = workerWritesFailed_.load(std::memory_order_acquire);
    d.workerHeartbeat = cachedStatus_.heartbeat;
    d.lastHeartbeatObservedMs = lastHeartbeatObservedMs_;
    d.lastWorkerOpUs = cachedStatus_.lastOpDurationUs;
    d.maxWorkerOpUs = cachedStatus_.maxOpDurationUs;
    d.freeHeapBytes = cachedStatus_.freeHeapBytes;
    d.minFreeHeapBytes = cachedStatus_.minFreeHeapBytes;
    d.stackHighWaterBytes = cachedStatus_.stackHighWaterBytes;
    return d;
}

bool NetworkWorkerBridge::portWifiBegin(void* ctx, const WifiCredentials& creds, uint32_t attemptId) {
    auto& self = *static_cast<NetworkWorkerBridge*>(ctx);
    WorkerControlCmd cmd{};
    cmd.kind = WorkerControlKind::WifiBegin;
    cmd.generation = self.generation_.load(std::memory_order_acquire);
    cmd.id = attemptId;
    cmd.wifiChannel = creds.channel;
    copyBounded(cmd.textA, sizeof(cmd.textA), creds.ssid);
    copyBounded(cmd.textB, sizeof(cmd.textB), creds.password);
    if (!self.controlToWorker_.tryPush(cmd)) {
        ++self.controlDropFullCount_;
        return false;
    }
    return true;
}

void NetworkWorkerBridge::portWifiAbort(void* ctx, uint32_t attemptId) {
    auto& self = *static_cast<NetworkWorkerBridge*>(ctx);
    WorkerControlCmd cmd{};
    cmd.kind = WorkerControlKind::WifiAbort;
    cmd.generation = self.generation_.load(std::memory_order_acquire);
    cmd.id = attemptId;
    if (!self.controlToWorker_.tryPush(cmd)) {
        ++self.controlDropFullCount_;
    }
}

WifiTransportStatus NetworkWorkerBridge::portWifiPoll(void* ctx,
                                                      uint32_t /*expectedAttemptId*/,
                                                      uint32_t& outAttemptId) {
    auto& self = *static_cast<NetworkWorkerBridge*>(ctx);
    self.drainStatusQueueInternal(nullptr);
    outAttemptId = self.cachedStatus_.wifiAttemptId;
    return self.cachedStatus_.wifiStatus;
}

uint32_t NetworkWorkerBridge::portWifiReadIp(void* ctx) {
    auto& self = *static_cast<NetworkWorkerBridge*>(ctx);
    self.drainStatusQueueInternal(nullptr);
    return self.cachedStatus_.ipv4;
}

bool NetworkWorkerBridge::portNtpStart(void* ctx,
                                       const NtpConfig& ntp,
                                       const TimezoneConfig& tz,
                                       uint32_t requestId) {
    auto& self = *static_cast<NetworkWorkerBridge*>(ctx);
    WorkerControlCmd cmd{};
    cmd.kind = WorkerControlKind::NtpStart;
    cmd.generation = self.generation_.load(std::memory_order_acquire);
    cmd.id = requestId;
    cmd.tzUtcOffsetSec = tz.utcOffsetSec;
    cmd.tzDaylightOffsetSec = tz.daylightOffsetSec;
    copyBounded(cmd.textA, sizeof(cmd.textA), ntp.primaryServer);
    copyBounded(cmd.textB, sizeof(cmd.textB), ntp.backupServer);
    if (!self.controlToWorker_.tryPush(cmd)) {
        ++self.controlDropFullCount_;
        return false;
    }
    return true;
}

void NetworkWorkerBridge::portNtpStop(void* ctx, uint32_t requestId) {
    auto& self = *static_cast<NetworkWorkerBridge*>(ctx);
    WorkerControlCmd cmd{};
    cmd.kind = WorkerControlKind::NtpStop;
    cmd.generation = self.generation_.load(std::memory_order_acquire);
    cmd.id = requestId;
    if (!self.controlToWorker_.tryPush(cmd)) {
        ++self.controlDropFullCount_;
    }
}

bool NetworkWorkerBridge::portNtpPoll(void* ctx,
                                      uint32_t /*expectedRequestId*/,
                                      uint32_t& outRequestId,
                                      int64_t& outEpochUtcSec,
                                      uint32_t& outSyncSeq) {
    NtpEpochSample sample{};
    if (!portNtpPollCaptured(ctx, 0u, outRequestId, sample, outSyncSeq)) {
        return false;
    }
    outEpochUtcSec = sample.utcEpochSec;
    return true;
}

bool NetworkWorkerBridge::portNtpPollCaptured(void* ctx,
                                              uint32_t /*expectedRequestId*/,
                                              uint32_t& outRequestId,
                                              NtpEpochSample& outSample,
                                              uint32_t& outSyncSeq) {
    auto& self = *static_cast<NetworkWorkerBridge*>(ctx);
    self.drainStatusQueueInternal(nullptr);
    if (!self.cachedStatus_.ntpHasEpoch) {
        return false;
    }
    outRequestId = self.cachedStatus_.ntpRequestId;
    outSample = {self.cachedStatus_.ntpEpochUtcSec, self.cachedStatus_.ntpCapturedAtMs,
                 self.cachedStatus_.ntpEpochFractionMs};
    outSyncSeq = self.cachedStatus_.ntpSyncSeq;
    return true;
}

bool NetworkWorkerBridge::portBlynkBegin(void* ctx,
                                         const BlynkCredentials& creds,
                                         const BlynkServerConfig& server,
                                         uint32_t attemptId) {
    auto& self = *static_cast<NetworkWorkerBridge*>(ctx);
    WorkerControlCmd cmd{};
    cmd.kind = WorkerControlKind::BlynkConnect;
    cmd.generation = self.generation_.load(std::memory_order_acquire);
    cmd.id = attemptId;
    cmd.blynkPort = server.port;
    cmd.blynkUseTls = server.useTls;
    copyBounded(cmd.textA, sizeof(cmd.textA), creds.authToken);
    copyBounded(cmd.textB, sizeof(cmd.textB), server.host);
    copyBounded(cmd.textC, sizeof(cmd.textC), creds.templateId);
    if (!self.controlToWorker_.tryPush(cmd)) {
        ++self.controlDropFullCount_;
        return false;
    }
    return true;
}

void NetworkWorkerBridge::portBlynkAbort(void* ctx, uint32_t attemptId) {
    auto& self = *static_cast<NetworkWorkerBridge*>(ctx);
    WorkerControlCmd cmd{};
    cmd.kind = WorkerControlKind::BlynkAbort;
    cmd.generation = self.generation_.load(std::memory_order_acquire);
    cmd.id = attemptId;
    if (!self.controlToWorker_.tryPush(cmd)) {
        ++self.controlDropFullCount_;
    }
}

BlynkTransportStatus NetworkWorkerBridge::portBlynkPoll(void* ctx,
                                                        uint32_t /*expectedAttemptId*/,
                                                        uint32_t& outAttemptId) {
    auto& self = *static_cast<NetworkWorkerBridge*>(ctx);
    self.drainStatusQueueInternal(nullptr);
    outAttemptId = self.cachedStatus_.blynkAttemptId;
    return self.cachedStatus_.blynkStatus;
}

bool NetworkWorkerBridge::portBlynkWritePin(void* ctx,
                                            uint32_t sessionId,
                                            const BlynkPinWrite& write,
                                            bool& outDeliveryConfirmed) {
    return portBlynkWritePinAsync(ctx, sessionId, 0u, write, outDeliveryConfirmed);
}

bool NetworkWorkerBridge::portBlynkWritePinAsync(void* ctx,
                                                 uint32_t sessionId,
                                                 uint32_t writeToken,
                                                 const BlynkPinWrite& write,
                                                 bool& outDeliveryConfirmed) {
    auto& self = *static_cast<NetworkWorkerBridge*>(ctx);
    // Honest Blynk contract: queuing to Core-0 worker NEVER confirms cloud delivery.
    outDeliveryConfirmed = false;
    const uint32_t curGen = self.generation_.load(std::memory_order_acquire);
    WorkerTelemetryCmd cmd{};
    cmd.generation = curGen;
    cmd.blynkAttemptId = self.cachedStatus_.blynkAttemptId;
    cmd.sessionId = sessionId;
    cmd.writeToken = writeToken;
    cmd.pinWrite = write;
    if (!self.telemetryToWorker_.tryPush(cmd)) {
        ++self.telemetryDropFullCount_;
        return false;
    }
    if (writeToken != 0u) {
        self.lastPushedWriteGen_ = curGen;
        self.lastPushedWriteToken_ = writeToken;
    }
    return true;
}

TransportWriteOutcome NetworkWorkerBridge::portBlynkPollWriteOutcome(void* ctx,
                                                                     uint32_t sessionId,
                                                                     uint32_t writeToken) {
    auto& self = *static_cast<NetworkWorkerBridge*>(ctx);
    const uint32_t curGen = self.generation_.load(std::memory_order_acquire);
    WorkerWriteResult pkt{};
    for (std::size_t i = 0u; i < kTelemetryQueueCapacity; ++i) {
        if (!self.writeResultToCore1_.tryPop(pkt)) {
            break;
        }
        if (pkt.sessionId == sessionId && pkt.writeToken == writeToken) {
            self.lastWriteResult_ = pkt;
        }
    }
    if (self.lastWriteResult_.sessionId == sessionId &&
        self.lastWriteResult_.writeToken == writeToken) {
        if (self.lastWriteResult_.generation != curGen) {
            return TransportWriteOutcome::AmbiguousReset;
        }
        return self.lastWriteResult_.outcome;
    }
    if (writeToken == self.lastPushedWriteToken_ && self.lastPushedWriteGen_ != curGen) {
        return TransportWriteOutcome::AmbiguousReset;
    }
    return TransportWriteOutcome::Pending;
}

bool NetworkWorkerBridge::portBlynkPollCommand(void* ctx,
                                               uint32_t expectedSessionId,
                                               BlynkIncomingCommand& outCmd) {
    auto& self = *static_cast<NetworkWorkerBridge*>(ctx);
    const uint32_t curGen = self.generation_.load(std::memory_order_acquire);
    if (portBlynkPollUrgentPause(ctx, self.cachedStatus_.blynkAttemptId, expectedSessionId, outCmd)) {
        return true;
    }
    WorkerRemoteCmdPacket pkt{};
    // Dedicated high-priority queue independent of telemetryToWorker_.
    for (std::size_t i = 0u; i < kRemoteCmdQueueCapacity; ++i) {
        if (!self.remoteCmdToCore1_.tryPop(pkt)) {
            return false;
        }
        if (pkt.generation != curGen ||
            (pkt.blynkAttemptId != 0u && pkt.blynkAttemptId != self.cachedStatus_.blynkAttemptId)) {
            ++self.staleRemoteCmdDiscardCount_;
            continue;
        }
        outCmd = pkt.command;
        if (outCmd.sessionId == 0u && pkt.blynkAttemptId != 0u &&
            pkt.blynkAttemptId == self.cachedStatus_.blynkAttemptId) {
            outCmd.sessionId = expectedSessionId;
        }
        return true;
    }
    return false;
}

bool NetworkWorkerBridge::portBlynkPollUrgentPause(void* ctx, uint32_t expectedAttemptId,
                                                   uint32_t expectedSessionId, BlynkIncomingCommand& outCmd) {
    auto& self = *static_cast<NetworkWorkerBridge*>(ctx);
    const uint32_t version = self.pauseVersion_.load();
    if (version == 0u || version == self.lastConsumedPauseVersion_ || (version & 1u) != 0u) {
        return false;
    }
    const uint32_t generation = self.pauseGeneration_.load();
    const uint32_t attempt = self.pauseAttemptId_.load();
    const uint32_t session = self.pauseSessionId_.load();
    const uint32_t seq = self.pauseCommandSeq_.load();
    const bool retained = self.pauseRetained_.load() != 0u;
    if (version != self.pauseVersion_.load()) {
        return false;
    }
    self.lastConsumedPauseVersion_ = version;
    if (generation != self.generation_.load(std::memory_order_acquire) ||
        attempt == 0u || attempt != expectedAttemptId || attempt != self.cachedStatus_.blynkAttemptId ||
        self.cachedStatus_.blynkStatus != BlynkTransportStatus::Connected ||
        (session != 0u && session != expectedSessionId)) {
        ++self.staleRemoteCmdDiscardCount_;
        return false;
    }
    outCmd = {config::BlynkPins::kAutoMode, 0, expectedSessionId, seq, retained};
    return true;
}

void NetworkWorkerBridge::publishUrgentPause(const BlynkIncomingCommand& cmd) {
    uint32_t next = pauseVersion_.load(std::memory_order_relaxed) + 2u;
    if (next == 0u) {
        next = 2u;
    }
    // Sequential consistency keeps both version reads ordered with all payload fields.
    pauseVersion_.store(next - 1u);
    pauseGeneration_.store(workerGeneration_);
    pauseAttemptId_.store(workerBlynkAttemptId_);
    pauseSessionId_.store(cmd.sessionId);
    pauseCommandSeq_.store(cmd.commandSeq);
    pauseRetained_.store(cmd.retained ? 1u : 0u);
    pauseVersion_.store(next);
}

bool NetworkWorkerBridge::pushIncomingRemoteCommand(const BlynkIncomingCommand& cmd) {
    if (cmd.vpin == config::BlynkPins::kAutoMode && cmd.intValue == 0) {
        publishUrgentPause(cmd);
        return true;
    }
    WorkerRemoteCmdPacket pkt{};
    // Tag with Core-0's active workerGeneration_ (not Core-1's generation_) so an in-flight
    // BLYNK_WRITE(V4) callback racing with requestWorkerReset() is rejected as stale by Core 1.
    pkt.generation = workerGeneration_;
    pkt.blynkAttemptId = workerBlynkAttemptId_;
    pkt.command = cmd;
    if (!remoteCmdToCore1_.tryPush(pkt)) {
        const uint32_t next = workerRemoteCmdDropCount_.load(std::memory_order_relaxed) + 1u;
        workerRemoteCmdDropCount_.store(next, std::memory_order_release);
        return false;
    }
    return true;
}

void NetworkWorkerBridge::stepWorker(WorkerBackendPort& backend,
                                     uint32_t workerNowMs,
                                     uint32_t opDurationUs) {
    if (!backend.bound()) {
        return;
    }

    auto syncWorkerGeneration = [&](uint32_t targetGen) {
        if (targetGen != workerGeneration_) {
            backend.blynkAbort(backend.context);
            backend.ntpStop(backend.context);
            backend.wifiAbort(backend.context);
            workerGeneration_ = targetGen;
            workerWifiAttemptId_ = 0u;
            workerNtpRequestId_ = 0u;
            workerBlynkAttemptId_ = 0u;
        }
    };

    syncWorkerGeneration(generation_.load(std::memory_order_acquire));

    // 1. Drain control commands first (priority over telemetry writes).
    WorkerControlCmd ctrl{};
    for (std::size_t i = 0u; i < kControlQueueCapacity; ++i) {
        if (!controlToWorker_.tryPop(ctrl)) {
            break;
        }
        const uint32_t curGen = generation_.load(std::memory_order_acquire);
        // Sync generation immediately even if ResetSession was dropped under a full control ring (M2-02).
        syncWorkerGeneration(curGen);
        if (ctrl.generation != curGen) {
            continue;
        }
        switch (ctrl.kind) {
            case WorkerControlKind::ResetSession:
                backend.blynkAbort(backend.context);
                backend.ntpStop(backend.context);
                backend.wifiAbort(backend.context);
                workerGeneration_ = ctrl.generation;
                workerWifiAttemptId_ = 0u;
                workerNtpRequestId_ = 0u;
                workerBlynkAttemptId_ = 0u;
                break;
            case WorkerControlKind::WifiBegin:
                workerWifiAttemptId_ = ctrl.id;
                backend.wifiBegin(backend.context, ctrl.textA, ctrl.textB, ctrl.wifiChannel);
                break;
            case WorkerControlKind::WifiAbort:
                if (ctrl.id == 0u || ctrl.id == workerWifiAttemptId_) {
                    backend.wifiAbort(backend.context);
                }
                break;
            case WorkerControlKind::NtpStart:
                workerNtpRequestId_ = ctrl.id;
                backend.ntpStart(backend.context, ctrl.textA, ctrl.textB,
                                 ctrl.tzUtcOffsetSec, ctrl.tzDaylightOffsetSec);
                break;
            case WorkerControlKind::NtpStop:
                if (ctrl.id == 0u || ctrl.id == workerNtpRequestId_) {
                    backend.ntpStop(backend.context);
                }
                break;
            case WorkerControlKind::BlynkConnect:
                workerBlynkAttemptId_ = ctrl.id;
                backend.blynkConnect(backend.context, ctrl.textC, ctrl.textA,
                                     ctrl.textB, ctrl.blynkPort, ctrl.blynkUseTls);
                break;
            case WorkerControlKind::BlynkAbort:
                if (ctrl.id == 0u || ctrl.id == workerBlynkAttemptId_) {
                    backend.blynkAbort(backend.context);
                }
                break;
            default:
                break;
        }
    }

    // 2. Poll live transport status & execute bounded outbound telemetry writes.
    uint32_t ipv4 = 0u;
    const WifiTransportStatus wStatus = backend.wifiPoll(backend.context, ipv4);

    NtpEpochSample sample{0, workerNowMs, 0u};
    uint32_t syncSeq = 0u;
    const bool hasEpoch = backend.ntpPollCapturedEpoch
        ? backend.ntpPollCapturedEpoch(backend.context, sample, syncSeq)
        : backend.ntpPollEpoch(backend.context, sample.utcEpochSec, syncSeq);

    const BlynkTransportStatus bStatus = backend.blynkPoll(backend.context);

    // Process up to kTelemetryQueueCapacity queued writes per worker pass (discards stale generations).
    WorkerTelemetryCmd tel{};
    for (std::size_t i = 0u; i < kTelemetryQueueCapacity; ++i) {
        if (!telemetryToWorker_.tryPop(tel)) {
            break;
        }
        const uint32_t curGen = generation_.load(std::memory_order_acquire);
        TransportWriteOutcome outcome = TransportWriteOutcome::RejectedLocal;
        if (tel.generation != curGen || tel.generation != workerGeneration_ ||
            (tel.blynkAttemptId != 0u && tel.blynkAttemptId != workerBlynkAttemptId_)) {
            const uint32_t next = workerStaleWriteDiscardCount_.load(std::memory_order_relaxed) + 1u;
            workerStaleWriteDiscardCount_.store(next, std::memory_order_release);
            outcome = TransportWriteOutcome::AmbiguousReset;
        } else if (bStatus != BlynkTransportStatus::Connected) {
            const uint32_t next = workerWritesFailed_.load(std::memory_order_relaxed) + 1u;
            workerWritesFailed_.store(next, std::memory_order_release);
            outcome = TransportWriteOutcome::RejectedLocal;
        } else if (backend.blynkWritePin(backend.context, tel.pinWrite)) {
            const uint32_t next = workerWritesSubmitted_.load(std::memory_order_relaxed) + 1u;
            workerWritesSubmitted_.store(next, std::memory_order_release);
            outcome = TransportWriteOutcome::SubmittedLocally;
        } else {
            const uint32_t next = workerWritesFailed_.load(std::memory_order_relaxed) + 1u;
            workerWritesFailed_.store(next, std::memory_order_release);
            outcome = TransportWriteOutcome::RejectedLocal;
        }
        if (tel.writeToken != 0u) {
            WorkerWriteResult wr{};
            wr.generation = tel.generation;
            wr.blynkAttemptId = tel.blynkAttemptId;
            wr.sessionId = tel.sessionId;
            wr.writeToken = tel.writeToken;
            wr.outcome = outcome;
            (void)writeResultToCore1_.tryPush(wr);
        }
    }

    // 3. Publish fresh worker status snapshot to Core 1 (non-blocking; drops newest snapshot if full,
    //    retried with latest state on the next worker pass).
    ++workerHeartbeat_;
    if (opDurationUs > workerMaxOpUs_) {
        workerMaxOpUs_ = opDurationUs;
    }

    WorkerStatusSnapshot snap{};
    snap.generation = workerGeneration_;
    snap.wifiAttemptId = workerWifiAttemptId_;
    snap.wifiStatus = wStatus;
    snap.ipv4 = ipv4;
    snap.ntpRequestId = workerNtpRequestId_;
    snap.ntpHasEpoch = hasEpoch;
    snap.ntpEpochUtcSec = sample.utcEpochSec;
    snap.ntpSyncSeq = syncSeq;
    snap.ntpCapturedAtMs = sample.capturedAtMs;
    snap.ntpEpochFractionMs = sample.millisecondsInSecond;
    snap.blynkAttemptId = workerBlynkAttemptId_;
    snap.blynkStatus = bStatus;
    snap.heartbeat = workerHeartbeat_;
    snap.workerNowMs = workerNowMs;
    snap.lastOpDurationUs = opDurationUs;
    snap.maxOpDurationUs = workerMaxOpUs_;
    if (backend.sampleMetrics != nullptr) {
        backend.sampleMetrics(backend.context,
                              snap.freeHeapBytes,
                              snap.minFreeHeapBytes,
                              snap.stackHighWaterBytes);
    }
    (void)statusToCore1_.tryPush(snap);
}

}  // namespace orange_sorter::cloud
