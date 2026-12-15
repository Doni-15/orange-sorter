#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <queue>
#include <string>
#include <vector>
#include <unity.h>

#include "../test_event_logging/Oracle.hpp"
#include "../test_network_time/Oracle.hpp"
#include "cloud/CloudClient.hpp"

namespace cloud_client_test {

using namespace orange_sorter;
using namespace orange_sorter::application;
using namespace orange_sorter::cloud;
using namespace orange_sorter::config;
using namespace orange_sorter::hardware;
using namespace orange_sorter::models;
using network_time_test::VirtualClock;

struct RecordedWrite {
    uint32_t sessionId = 0u;
    uint32_t uptimeMs = 0u;
    BlynkPinWrite write{};
};

struct FakeBlynkTransport {
    explicit FakeBlynkTransport(VirtualClock* c = nullptr) : clock(c) {}
    VirtualClock* clock = nullptr;
    bool acceptBegin = true;
    BlynkTransportStatus status = BlynkTransportStatus::Disconnected;
    std::optional<uint32_t> overrideAttemptId{};
    bool acceptWrite = true;
    int failOnWriteNumber = -1;  // 1-based write index that fails once (-1 = disabled)
    bool confirmDelivery = false;  // Standard Blynk.virtualWrite() NEVER confirms delivery!
    std::queue<BlynkIncomingCommand> incomingCommands{};

    uint32_t beginCostUs = 60u;
    uint32_t abortCostUs = 25u;
    uint32_t pollStatusCostUs = 15u;
    uint32_t writeCostUs = 80u;
    uint32_t pollCmdCostUs = 15u;

    unsigned beginCalls = 0u;
    unsigned abortCalls = 0u;
    unsigned pollStatusCalls = 0u;
    unsigned writeCalls = 0u;
    unsigned pollCmdCalls = 0u;
    uint32_t lastAttemptId = 0u;
    uint32_t lastAbortedAttemptId = 0u;
    std::string lastTemplateId;
    std::string lastTemplateName;
    std::string lastAuthToken;
    std::string lastHost;
    uint16_t lastPort = 0u;
    bool lastUseTls = false;
    std::vector<RecordedWrite> writes{};

    BlynkTransportPort port() {
        return {
            this,
            [](void* ctx, const BlynkCredentials& creds, const BlynkServerConfig& srv, uint32_t attemptId) {
                auto& b = *static_cast<FakeBlynkTransport*>(ctx);
                ++b.beginCalls;
                b.lastAttemptId = attemptId;
                b.lastTemplateId = creds.templateId ? creds.templateId : "";
                b.lastTemplateName = creds.templateName ? creds.templateName : "";
                b.lastAuthToken = creds.authToken ? creds.authToken : "";
                b.lastHost = srv.host ? srv.host : "";
                b.lastPort = srv.port;
                b.lastUseTls = srv.useTls;
                if (b.clock) b.clock->advanceUs(b.beginCostUs);
                if (!b.acceptBegin) {
                    return false;
                }
                if (b.status == BlynkTransportStatus::Disconnected) {
                    b.status = BlynkTransportStatus::Connecting;
                }
                return true;
            },
            [](void* ctx, uint32_t attemptId) {
                auto& b = *static_cast<FakeBlynkTransport*>(ctx);
                ++b.abortCalls;
                b.lastAbortedAttemptId = attemptId;
                if (b.clock) b.clock->advanceUs(b.abortCostUs);
                b.status = BlynkTransportStatus::Disconnected;
            },
            [](void* ctx, uint32_t expectedAttemptId, uint32_t& outAttemptId) {
                auto& b = *static_cast<FakeBlynkTransport*>(ctx);
                ++b.pollStatusCalls;
                if (b.clock) b.clock->advanceUs(b.pollStatusCostUs);
                outAttemptId = b.overrideAttemptId ? *b.overrideAttemptId : expectedAttemptId;
                return b.status;
            },
            [](void* ctx, uint32_t sessionId, const BlynkPinWrite& w, bool& outConfirmed) {
                auto& b = *static_cast<FakeBlynkTransport*>(ctx);
                ++b.writeCalls;
                outConfirmed = false;
                if (b.clock) b.clock->advanceUs(b.writeCostUs);
                if (!b.acceptWrite || (b.failOnWriteNumber > 0 && static_cast<int>(b.writeCalls) == b.failOnWriteNumber)) {
                    b.status = BlynkTransportStatus::Disconnected;
                    return false;
                }
                const uint32_t nowMs = b.clock ? b.clock->nowMs() : 0u;
                b.writes.push_back({sessionId, nowMs, w});
                outConfirmed = b.confirmDelivery;
                return true;
            },
            [](void* ctx, uint32_t, BlynkIncomingCommand& outCmd) {
                auto& b = *static_cast<FakeBlynkTransport*>(ctx);
                ++b.pollCmdCalls;
                if (b.clock) b.clock->advanceUs(b.pollCmdCostUs);
                if (b.incomingCommands.empty()) {
                    return false;
                }
                outCmd = b.incomingCommands.front();
                b.incomingCommands.pop();
                return true;
            }
        };
    }
};

inline CloudClientConfig makeValidCloudConfig(const char* tmplId = "TMPL6ORANGE01",
                                              const char* tmplName = "Orange Sorter",
                                              const char* token = "dummy-local-test-token-0123456789") {
    CloudClientConfig cfg{};
    cfg.credentials.templateId = tmplId;
    cfg.credentials.templateName = tmplName;
    cfg.credentials.authToken = token;
    cfg.server.host = "blynk.cloud";
    cfg.server.port = 443u;
    cfg.server.useTls = true;
    cfg.policy.connectTimeoutMs = 5'000u;
    cfg.policy.initialBackoffMs = 15'000u;
    cfg.policy.maxBackoffMs = 60'000u;
    cfg.policy.minWriteIntervalMs = 100u;
    cfg.policy.maxWritesPerTick = 1u;
    cfg.policy.maxTickDurationUs = 4'000u;
    return cfg;
}

inline NetworkStatusSnapshot makeOnlineNetwork(bool ntpSynced = true) {
    NetworkStatusSnapshot net{};
    net.wifiState = WifiState::Connected;
    net.wifiConnected = true;
    net.hasValidIp = true;
    net.ipv4 = 0xC0A80164u;
    net.internetStatus = ntpSynced ? InternetReachability::NtpReachable : InternetReachability::Unknown;
    net.timeState = ntpSynced ? TimeSyncState::Synchronized : TimeSyncState::Unsynchronized;
    net.wallClockValid = ntpSynced;
    net.ntpSynchronized = ntpSynced;
    net.blynkConnected = false;
    return net;
}

inline NetworkStatusSnapshot makeOfflineNetwork(bool wallHoldover = false) {
    NetworkStatusSnapshot net{};
    net.wifiState = WifiState::BackoffWait;
    net.wifiConnected = false;
    net.hasValidIp = false;
    net.ipv4 = 0u;
    net.internetStatus = InternetReachability::Unknown;
    net.timeState = wallHoldover ? TimeSyncState::Synchronized : TimeSyncState::Unsynchronized;
    net.wallClockValid = wallHoldover;
    net.ntpSynchronized = wallHoldover;
    net.blynkConnected = false;
    return net;
}

inline LocalSafetyGates makeAllGatesReady() {
    LocalSafetyGates g{};
    g.productionArmed = true;
    g.timingGateClosed = true;
    g.calibrationReady = true;
    g.modelReady = true;
    g.hardwareFaultActive = false;
    g.rehomeAuthorized = true;
    g.gatePathClear = true;
    g.downstreamClear = true;
    g.staleCycleActive = false;
    g.localStopRequested = false;
    return g;
}

inline StampedEventRecord makeStampedSuccessEvent(uint32_t cycleId,
                                                  uint32_t uptimeMs,
                                                  MaturityCategory maturity = MaturityCategory::Matang,
                                                  SizeCategory size = SizeCategory::Sedang,
                                                  bool wallClockSynced = true,
                                                  int64_t epochUtc = 1797163200LL) {
    const auto out = event_log_test::makeValidSuccessOutcome(cycleId, cycleId, uptimeMs, maturity, size);
    SortingEventRecord ev{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(mapOutcomeToEventRecord(out, ev)));
    StampedEventRecord st{};
    st.stage11Event = ev;
    st.stampedRecord = ev.record;
    st.timestamp.eventUptimeMs = uptimeMs;
    if (wallClockSynced) {
        st.timestamp.source = TimestampSource::WallClockUtcSynced;
        st.timestamp.utcEpochSec = epochUtc;
        st.timestamp.wifiConnected = true;
        TEST_ASSERT_TRUE(formatUtcIso8601(epochUtc, st.timestamp.utcIso8601));
        TEST_ASSERT_TRUE(formatLocalIso(epochUtc, TimezoneConfig{7 * 3600, 0}, st.timestamp.localIso));
        std::memcpy(st.stampedRecord.timestampIso, st.timestamp.localIso, sizeof(st.stampedRecord.timestampIso));
    } else {
        st.timestamp.source = TimestampSource::UptimeOnly;
        st.stampedRecord.timestampIso[0] = '\0';
    }
    return st;
}

inline const BlynkPinWrite* findPinInBatch(const BlynkWriteBatch& batch, uint8_t vpin) {
    for (uint8_t i = 0; i < batch.count; ++i) {
        if (batch.items[i].vpin == vpin) {
            return &batch.items[i];
        }
    }
    return nullptr;
}

// Independent V0-V14 mapping oracle validating every pin, unit, enum, counter, and absence rule.
inline void assertBatchMatchesIndependentOracle(const StampedEventRecord& stamped,
                                                const SortingCountersSnapshot& counters,
                                                const SystemLiveStatus& liveStatus,
                                                bool remotePaused,
                                                const BlynkWriteBatch& batch) {
    const auto& ev = stamped.stage11Event;
    TEST_ASSERT_TRUE(batch.count > 0u && batch.count <= kMaxBlynkBatchWrites);

    // V4 (Auto Mode, Cloud -> ESP) MUST NEVER be written by telemetry batches!
    TEST_ASSERT_NULL(findPinInBatch(batch, BlynkPins::kAutoMode));

    // V11 (Event Log) MUST be strictly LAST and <= 116 bytes (safe inside BLYNK_MAX_SENDBYTES=128).
    TEST_ASSERT_EQUAL_UINT8(BlynkPins::kEventLog, batch.items[batch.count - 1u].vpin);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkValueKind::String),
                            static_cast<uint8_t>(batch.items[batch.count - 1u].kind));
    const std::size_t logLen = std::strlen(batch.items[batch.count - 1u].stringValue);
    TEST_ASSERT_TRUE(logLen > 0u && logLen <= kMaxBlynkStringPayloadLen);

    // Uniqueness of every VPin in batch.
    for (uint8_t i = 0; i < batch.count; ++i) {
        for (uint8_t j = i + 1u; j < batch.count; ++j) {
            TEST_ASSERT_NOT_EQUAL(batch.items[i].vpin, batch.items[j].vpin);
        }
    }

    // V0, V5, V6: present iff hasColor && color.valid (NEVER fabricated as 0!).
    const auto* wR = findPinInBatch(batch, BlynkPins::kRed);
    const auto* wG = findPinInBatch(batch, BlynkPins::kGreen);
    const auto* wB = findPinInBatch(batch, BlynkPins::kBlue);
    if (ev.hasColor && ev.record.measurement.color.valid) {
        TEST_ASSERT_NOT_NULL(wR);
        TEST_ASSERT_NOT_NULL(wG);
        TEST_ASSERT_NOT_NULL(wB);
        TEST_ASSERT_EQUAL_INT32(static_cast<int32_t>(ev.record.measurement.color.red), wR->intValue);
        TEST_ASSERT_EQUAL_INT32(static_cast<int32_t>(ev.record.measurement.color.green), wG->intValue);
        TEST_ASSERT_EQUAL_INT32(static_cast<int32_t>(ev.record.measurement.color.blue), wB->intValue);
    } else {
        TEST_ASSERT_NULL(wR);
        TEST_ASSERT_NULL(wG);
        TEST_ASSERT_NULL(wB);
    }

    // V1: Diameter cm (mm / 10.0), present iff hasSize && size.valid (NEVER fabricated as 0.0!).
    const auto* wD = findPinInBatch(batch, BlynkPins::kDiameterCm);
    if (ev.hasSize && ev.record.measurement.size.valid) {
        TEST_ASSERT_NOT_NULL(wD);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkValueKind::Double), static_cast<uint8_t>(wD->kind));
        const double expectedCm = static_cast<double>(ev.record.measurement.size.estimatedDiameterMm) / 10.0;
        TEST_ASSERT_TRUE(std::isfinite(wD->doubleValue));
        TEST_ASSERT_TRUE(std::fabs(wD->doubleValue - expectedCm) <= 0.001);
    } else {
        TEST_ASSERT_NULL(wD);
    }

    // V2 (Maturity ID), V12 (Size), V13 (Business Grade).
    const auto* wMat = findPinInBatch(batch, BlynkPins::kMaturityCategoryId);
    const auto* wSz = findPinInBatch(batch, BlynkPins::kSizeCategory);
    const auto* wGr = findPinInBatch(batch, BlynkPins::kBusinessGrade);
    TEST_ASSERT_NOT_NULL(wMat);
    TEST_ASSERT_NOT_NULL(wSz);
    TEST_ASSERT_NOT_NULL(wGr);
    const MaturityCategory expMat = ev.hasClassification ? ev.record.classification.maturity : MaturityCategory::Unknown;
    const SizeCategory expSz = ev.hasClassification ? ev.record.classification.size : SizeCategory::Unknown;
    const BusinessGrade expGr = ev.hasClassification ? ev.record.classification.businessGrade : BusinessGrade::Unknown;
    TEST_ASSERT_EQUAL_INT32(static_cast<int32_t>(expMat), wMat->intValue);

    const char* expSzStr = "Unknown";
    if (expSz == SizeCategory::Kecil) expSzStr = "Kecil";
    else if (expSz == SizeCategory::Sedang) expSzStr = "Sedang";
    else if (expSz == SizeCategory::Besar) expSzStr = "Besar";
    TEST_ASSERT_EQUAL_STRING(expSzStr, wSz->stringValue);

    const char* expGrStr = "N/A";
    if (expGr == BusinessGrade::Ekonomis) expGrStr = "Ekonomis";
    else if (expGr == BusinessGrade::Standar) expGrStr = "Standar";
    else if (expGr == BusinessGrade::Premium) expGrStr = "Premium";
    TEST_ASSERT_EQUAL_STRING(expGrStr, wGr->stringValue);

    // V8, V9, V3: exact single-source counters from SortingCountersSnapshot!
    const auto* wW1 = findPinInBatch(batch, BlynkPins::kMentahCounter);
    const auto* wW2 = findPinInBatch(batch, BlynkPins::kSetengahMatangCounter);
    const auto* wW3 = findPinInBatch(batch, BlynkPins::kMatangCounter);
    TEST_ASSERT_NOT_NULL(wW1);
    TEST_ASSERT_NOT_NULL(wW2);
    TEST_ASSERT_NOT_NULL(wW3);
    TEST_ASSERT_EQUAL_INT32(static_cast<int32_t>(counters.mentahCount), wW1->intValue);
    TEST_ASSERT_EQUAL_INT32(static_cast<int32_t>(counters.setengahMatangCount), wW2->intValue);
    TEST_ASSERT_EQUAL_INT32(static_cast<int32_t>(counters.matangCount), wW3->intValue);

    // V7 & V14: system status & fail-closed ready LED.
    const auto* wSt = findPinInBatch(batch, BlynkPins::kSystemStatus);
    const auto* wLed = findPinInBatch(batch, BlynkPins::kSystemReadyIndicator);
    TEST_ASSERT_NOT_NULL(wSt);
    TEST_ASSERT_NOT_NULL(wLed);
    const int32_t expLed =
        (liveStatus.sorterState == SystemState::Idle && liveStatus.safetyGates.allowsAutoSorting() && !remotePaused)
            ? 1
            : 0;
    TEST_ASSERT_EQUAL_INT32(expLed, wLed->intValue);

    // V10: explicitly prefixed "CMD " (commanded position, NOT measured physical position).
    const auto* wSrv = findPinInBatch(batch, BlynkPins::kServoStatus);
    TEST_ASSERT_NOT_NULL(wSrv);
    TEST_ASSERT_TRUE(std::strncmp(wSrv->stringValue, "CMD ", 4u) == 0);
}

inline void assertCloudSnapshotInvariants(const BlynkStatusSnapshot& s) {
    // Blynk connected strictly requires BlynkConnectionState::Connected AND wifiConnected.
    TEST_ASSERT_EQUAL(s.blynkState == BlynkConnectionState::Connected, s.blynkConnected);
    if (s.blynkConnected) {
        TEST_ASSERT_TRUE(s.wifiConnected);
        TEST_ASSERT_TRUE(s.activeSessionId != 0u);
    }
    // Confirmed deliveries can NEVER exceed submitted writes.
    TEST_ASSERT_TRUE(s.confirmedDeliveryCount <= s.submittedWriteCount);
    if (!s.deliveryConfirmationSupported) {
        TEST_ASSERT_EQUAL_UINT32(0u, s.confirmedDeliveryCount);
    }
    // AuthFailed never reports blynkConnected.
    if (s.blynkState == BlynkConnectionState::AuthFailed) {
        TEST_ASSERT_FALSE(s.blynkConnected);
    }
}

// Independent step-by-step reference FSM oracle for Stage 14 randomized fault injection.
struct ReferenceBlynkOracle {
    CloudClientConfig cfg{};
    uint32_t lastMs = 0u;
    uint64_t accumMs = 0u;
    bool autoConnect = true;

    BlynkConnectionState state = BlynkConnectionState::WaitingForWifi;
    BlynkFailureReason lastFailure = BlynkFailureReason::None;
    bool blynkConnected = false;
    bool remotePaused = false;
    uint32_t consecutiveFailures = 0u;
    uint32_t currentBackoffMs = 0u;
    uint32_t disconnectCount = 0u;
    uint32_t authFailureCount = 0u;
    uint32_t staleCallbackCount = 0u;
    uint32_t submittedWriteCount = 0u;
    uint32_t confirmedDeliveryCount = 0u;
    uint32_t partialBatchFailureCount = 0u;
    uint32_t timingOverrunCount = 0u;
    uint32_t acceptedCmdCount = 0u;
    uint32_t rejectedCmdCount = 0u;
    bool hasAcceptedCmdSeq = false;
    uint32_t lastAcceptedCmdSeq = 0u;
    uint32_t activeSessionId = 0u;
    uint32_t nextSessionId = 1u;

    unsigned abortCalls = 0u;
    bool pendingAbort = false;

    uint64_t timerStartMs = 0u;
    bool hasWritten = false;
    uint64_t lastWriteMs = 0u;
    bool statusSyncPending = false;
    uint8_t statusSyncCursor = 0u;
    uint8_t statusSyncCount = 5u;

    void init(const CloudClientConfig& c, uint32_t startMs) {
        *this = ReferenceBlynkOracle{};
        cfg = c;
        lastMs = startMs;
        autoConnect = true;
        state = BlynkConnectionState::WaitingForWifi;
    }

    void failToBackoff(BlynkFailureReason r) {
        blynkConnected = false;
        activeSessionId = 0u;
        lastFailure = r;
        ++consecutiveFailures;
        currentBackoffMs = network_time_test::referenceExpectedBackoffMs(
            cfg.policy.initialBackoffMs, cfg.policy.maxBackoffMs, consecutiveFailures);
        timerStartMs = accumMs;
        state = BlynkConnectionState::BackoffWait;
    }

    void onDisconnectReq() {
        if (pendingAbort) {
            ++abortCalls;
            pendingAbort = false;
        } else if (state == BlynkConnectionState::Connecting || state == BlynkConnectionState::Connected) {
            ++abortCalls;
        }
        autoConnect = false;
        blynkConnected = false;
        activeSessionId = 0u;
        consecutiveFailures = 0u;
        currentBackoffMs = 0u;
        statusSyncPending = false;
        statusSyncCursor = 0u;
        state = BlynkConnectionState::Disconnected;
    }

    void onReconnectReq() {
        autoConnect = true;
        if (state == BlynkConnectionState::AuthFailed || state == BlynkConnectionState::BackoffWait) {
            currentBackoffMs = 0u;
            state = BlynkConnectionState::WaitingForWifi;
        }
    }

    void step(uint32_t nowMs,
              const NetworkStatusSnapshot& net,
              const SystemLiveStatus& live,
              bool allowIo,
              const FakeBlynkTransport& trBefore,
              bool hasCmd,
              const BlynkIncomingCommand& cmd,
              uint32_t actualElapsedUs) {
        const uint32_t d = nowMs - lastMs;
        if (d <= 0x7FFFFFFFu) {
            accumMs += d;
            lastMs = nowMs;
        }

        uint32_t priorAbortUs = 0u;
        if (allowIo && pendingAbort) {
            ++abortCalls;
            pendingAbort = false;
            priorAbortUs = trBefore.abortCostUs;
        }

        if (!net.wifiConnected) {
            if (state == BlynkConnectionState::Connected) {
                ++disconnectCount;
                if (allowIo) ++abortCalls;
                else pendingAbort = true;
                blynkConnected = false;
                activeSessionId = 0u;
                lastFailure = BlynkFailureReason::WifiUnavailable;
                state = BlynkConnectionState::WaitingForWifi;
            } else if (state == BlynkConnectionState::Connecting) {
                if (allowIo) ++abortCalls;
                else pendingAbort = true;
                lastFailure = BlynkFailureReason::WifiUnavailable;
                state = BlynkConnectionState::WaitingForWifi;
            } else if (state == BlynkConnectionState::BackoffWait) {
                currentBackoffMs = 0u;
                lastFailure = BlynkFailureReason::WifiUnavailable;
                state = BlynkConnectionState::WaitingForWifi;
            }
        } else if (allowIo) {
            if (state == BlynkConnectionState::WaitingForWifi ||
                (state == BlynkConnectionState::Disconnected && autoConnect)) {
                if (trBefore.acceptBegin) {
                    timerStartMs = accumMs;
                    state = BlynkConnectionState::Connecting;
                } else {
                    failToBackoff(BlynkFailureReason::TransportError);
                }
            } else if (state == BlynkConnectionState::BackoffWait) {
                if ((accumMs - timerStartMs) >= currentBackoffMs) {
                    if (trBefore.acceptBegin) {
                        timerStartMs = accumMs;
                        state = BlynkConnectionState::Connecting;
                    } else {
                        failToBackoff(BlynkFailureReason::TransportError);
                    }
                }
            } else if (state == BlynkConnectionState::Connecting) {
                bool done = false;
                if (trBefore.overrideAttemptId.has_value()) {
                    ++staleCallbackCount;
                } else if (trBefore.status == BlynkTransportStatus::Connected) {
                    state = BlynkConnectionState::Connected;
                    blynkConnected = true;
                    activeSessionId = nextSessionId++;
                    if (activeSessionId == 0u) activeSessionId = nextSessionId++;
                    hasAcceptedCmdSeq = false;
                    lastAcceptedCmdSeq = 0u;
                    consecutiveFailures = 0u;
                    currentBackoffMs = 0u;
                    lastFailure = BlynkFailureReason::None;
                    statusSyncPending = true;
                    statusSyncCursor = 0u;
                    done = true;
                } else if (trBefore.status == BlynkTransportStatus::InvalidToken) {
                    ++abortCalls;
                    state = BlynkConnectionState::AuthFailed;
                    blynkConnected = false;
                    activeSessionId = 0u;
                    lastFailure = BlynkFailureReason::AuthInvalidToken;
                    ++authFailureCount;
                    done = true;
                } else if (trBefore.status != BlynkTransportStatus::Connecting) {
                    ++abortCalls;
                    failToBackoff(trBefore.status == BlynkTransportStatus::ConnectFailed
                                      ? BlynkFailureReason::ConnectFailed
                                      : BlynkFailureReason::ConnectionLost);
                    done = true;
                }
                if (!done && (accumMs - timerStartMs) >= cfg.policy.connectTimeoutMs) {
                    ++abortCalls;
                    failToBackoff(BlynkFailureReason::ConnectTimeout);
                }
            } else if (state == BlynkConnectionState::Connected) {
                if (trBefore.overrideAttemptId.has_value()) {
                    ++staleCallbackCount;
                } else if (trBefore.status == BlynkTransportStatus::InvalidToken) {
                    ++disconnectCount;
                    ++authFailureCount;
                    ++abortCalls;
                    blynkConnected = false;
                    activeSessionId = 0u;
                    lastFailure = BlynkFailureReason::AuthInvalidToken;
                    state = BlynkConnectionState::AuthFailed;
                } else if (trBefore.status != BlynkTransportStatus::Connected) {
                    ++disconnectCount;
                    ++abortCalls;
                    failToBackoff(BlynkFailureReason::ConnectionLost);
                } else {
                    uint32_t midUs = priorAbortUs + trBefore.pollStatusCostUs;
                    if (midUs <= cfg.policy.maxTickDurationUs) {
                        midUs += trBefore.pollCmdCostUs;
                        if (hasCmd) {
                            const bool staleSess = (cmd.sessionId != activeSessionId);
                            const bool staleSeq = (cmd.commandSeq == 0u) ||
                                (hasAcceptedCmdSeq &&
                                 (cmd.commandSeq == lastAcceptedCmdSeq ||
                                  (cmd.commandSeq - lastAcceptedCmdSeq) > 0x7FFFFFFFu));
                            if (cmd.vpin != BlynkPins::kAutoMode || staleSess || staleSeq ||
                                (cmd.intValue != 0 && cmd.intValue != 1)) {
                                ++rejectedCmdCount;
                            } else if (cmd.intValue == 0) {
                                if (!remotePaused) {
                                    statusSyncPending = true;
                                    statusSyncCursor = 0u;
                                }
                                remotePaused = true;
                                hasAcceptedCmdSeq = true;
                                lastAcceptedCmdSeq = cmd.commandSeq;
                                ++acceptedCmdCount;
                            } else {
                                const auto& g = live.safetyGates;
                                const bool ok = !cmd.retained && g.productionArmed && g.timingGateClosed &&
                                    g.calibrationReady && g.modelReady && !g.hardwareFaultActive &&
                                    !g.staleCycleActive && !g.localStopRequested &&
                                    g.rehomeAuthorized && g.gatePathClear && g.downstreamClear;
                                if (ok) {
                                    if (remotePaused) {
                                        statusSyncPending = true;
                                        statusSyncCursor = 0u;
                                    }
                                    remotePaused = false;
                                    hasAcceptedCmdSeq = true;
                                    lastAcceptedCmdSeq = cmd.commandSeq;
                                    ++acceptedCmdCount;
                                } else {
                                    ++rejectedCmdCount;
                                }
                            }
                            hasWritten = true;
                            lastWriteMs = accumMs;
                        } else if (midUs <= cfg.policy.maxTickDurationUs && statusSyncPending) {
                            const bool rateOk = !hasWritten || (accumMs - lastWriteMs) >= cfg.policy.minWriteIntervalMs;
                            if (rateOk) {
                                if (trBefore.acceptWrite) {
                                    ++submittedWriteCount;
                                    if (trBefore.confirmDelivery) ++confirmedDeliveryCount;
                                    hasWritten = true;
                                    lastWriteMs = accumMs;
                                    if (++statusSyncCursor >= statusSyncCount) {
                                        statusSyncPending = false;
                                        statusSyncCursor = 0u;
                                    }
                                } else {
                                    ++partialBatchFailureCount;
                                    ++disconnectCount;
                                    ++abortCalls;
                                    failToBackoff(BlynkFailureReason::TransportWriteFailed);
                                }
                            }
                        }
                    }
                }
            }
        }

        if (actualElapsedUs > cfg.policy.maxTickDurationUs) {
            ++timingOverrunCount;
        }
    }

    void assertMatches(const BlynkStatusSnapshot& s, unsigned actualAbortCalls) const {
        TEST_ASSERT_EQUAL_UINT(abortCalls, actualAbortCalls);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(state), static_cast<uint8_t>(s.blynkState));
        TEST_ASSERT_EQUAL(blynkConnected, s.blynkConnected);
        TEST_ASSERT_EQUAL(remotePaused, s.remotePaused);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(lastFailure), static_cast<uint8_t>(s.lastFailure));
        TEST_ASSERT_EQUAL_UINT32(consecutiveFailures, s.consecutiveFailures);
        TEST_ASSERT_EQUAL_UINT32(currentBackoffMs, s.currentBackoffMs);
        TEST_ASSERT_EQUAL_UINT32(disconnectCount, s.disconnectCount);
        TEST_ASSERT_EQUAL_UINT32(authFailureCount, s.authFailureCount);
        TEST_ASSERT_EQUAL_UINT32(staleCallbackCount, s.staleCallbackCount);
        TEST_ASSERT_EQUAL_UINT32(submittedWriteCount, s.submittedWriteCount);
        TEST_ASSERT_EQUAL_UINT32(confirmedDeliveryCount, s.confirmedDeliveryCount);
        TEST_ASSERT_EQUAL_UINT32(partialBatchFailureCount, s.partialBatchFailureCount);
        TEST_ASSERT_EQUAL_UINT32(timingOverrunCount, s.timingOverrunCount);
        TEST_ASSERT_EQUAL_UINT32(acceptedCmdCount, s.acceptedCommandCount);
        TEST_ASSERT_EQUAL_UINT32(rejectedCmdCount, s.rejectedCommandCount);
    }
};

}  // namespace cloud_client_test
