#pragma once

#include <cmath>
#include <cstring>
#include <limits>
#include <unity.h>

#include "Oracle.hpp"

namespace cloud_client_test {

inline void test_config_validation_ssot_defaults_placeholders_and_owned_credential_buffers() {
    // 1. SSOT defaults from CloudClientConfig{} (only credentials populated).
    CloudClientConfig ssot{};
    ssot.credentials.templateId = "TMPL6ORANGE01";
    ssot.credentials.templateName = "Orange Sorter";
    ssot.credentials.authToken = "local-unit-test-token-1234";
    TEST_ASSERT_TRUE(validateCloudClientConfig(ssot));
    TEST_ASSERT_EQUAL_UINT32(BlynkRuntimeConfig::kBlynkConnectTimeoutMs, ssot.policy.connectTimeoutMs);
    TEST_ASSERT_EQUAL_UINT32(BlynkRuntimeConfig::kWifiReconnectIntervalMs, ssot.policy.initialBackoffMs);
    TEST_ASSERT_EQUAL_UINT32(SystemConfig::kHealthyTickUs, ssot.policy.maxTickDurationUs);
    TEST_ASSERT_EQUAL_UINT32(kMinBlynkWriteIntervalMs, ssot.policy.minWriteIntervalMs);
    TEST_ASSERT_EQUAL_UINT8(1u, ssot.policy.maxWritesPerTick);

    // 2. Reject missing/placeholder/whitespace/control/overlong credentials & server.
    const auto base = makeValidCloudConfig();
    { auto c = base; c.credentials.templateId = nullptr; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.credentials.templateId = ""; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.credentials.templateId = "TMPL_REPLACE_ME"; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.credentials.templateId = "TMPL BAD"; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.credentials.templateName = nullptr; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.credentials.templateName = ""; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.credentials.templateName = "bad\nname"; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.credentials.authToken = nullptr; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.credentials.authToken = ""; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.credentials.authToken = "REPLACE_WITH_BLYNK_AUTH_TOKEN"; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.credentials.authToken = "tok with space"; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.server.host = nullptr; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.server.host = "blynk.cloud bad"; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.server.port = 0u; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }

    // 3. Reject invalid policy & Option A (> 4,000 us) & flood-unsafe write interval (< 100 ms / > 1 write/tick).
    { auto c = base; c.policy.connectTimeoutMs = 0u; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.policy.initialBackoffMs = 0u; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.policy.maxBackoffMs = c.policy.initialBackoffMs - 1u; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.policy.minWriteIntervalMs = 99u; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.policy.maxWritesPerTick = 0u; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.policy.maxWritesPerTick = 2u; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.policy.maxTickDurationUs = 0u; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.policy.maxTickDurationUs = 4'001u; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }

    // 4. Unbound ports & invalid config fail closed.
    VirtualClock clk;
    FakeBlynkTransport tr{&clk};
    CloudClient unboundClock(MonotonicClockPort{}, tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::TransportUnbound),
                            static_cast<uint8_t>(unboundClock.begin(base)));
    CloudClient unboundTr(clk.port(), BlynkTransportPort{});
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::TransportUnbound),
                            static_cast<uint8_t>(unboundTr.begin(base)));

    CloudClient client(clk.port(), tr.port());
    auto bad = base;
    bad.credentials.authToken = "REPLACE_WITH_BLYNK_AUTH_TOKEN";
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::InvalidConfig),
                            static_cast<uint8_t>(client.begin(bad)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkConnectionState::ConfigInvalid),
                            static_cast<uint8_t>(client.status().blynkState));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkFailureReason::MissingOrInvalidConfig),
                            static_cast<uint8_t>(client.status().lastFailure));

    // 5. Owned credential/host buffers (anti-DSE live overwrite + out-of-scope stack frame for ASan).
    char callerTmplId[33] = "TMPL6OWNED01";
    char callerTmplName[65] = "Orange Sorter Owned";
    char callerTok[65] = "owned-token-0001";
    char callerHost[65] = "sgp1.blynk.cloud";
    {
        auto c = makeValidCloudConfig(callerTmplId, callerTmplName, callerTok);
        c.server.host = callerHost;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok), static_cast<uint8_t>(client.begin(c)));
    }
    std::strcpy(callerTmplId, "CORRUPTED_ID");
    std::strcpy(callerTmplName, "CORRUPTED_NAME");
    std::strcpy(callerTok, "CORRUPTED_TOKEN");
    std::strcpy(callerHost, "corrupted.host");

    client.tick(makeOnlineNetwork(), {SystemState::Idle, {}}, true);
    TEST_ASSERT_EQUAL_STRING("TMPL6OWNED01", tr.lastTemplateId.c_str());
    TEST_ASSERT_EQUAL_STRING("Orange Sorter Owned", tr.lastTemplateName.c_str());
    TEST_ASSERT_EQUAL_STRING("owned-token-0001", tr.lastAuthToken.c_str());
    TEST_ASSERT_EQUAL_STRING("sgp1.blynk.cloud", tr.lastHost.c_str());
    TEST_ASSERT_EQUAL_STRING("CORRUPTED_ID", callerTmplId);
    TEST_ASSERT_EQUAL_STRING("CORRUPTED_TOKEN", callerTok);
    TEST_ASSERT_EQUAL_STRING("corrupted.host", callerHost);

    auto beginFromStackFrame = [&]() {
        char eId[33] = "TMPL6STACK99";
        char eTok[65] = "stack-frame-token-99";
        auto c = makeValidCloudConfig(eId, "Stack Frame", eTok);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok), static_cast<uint8_t>(client.begin(c)));
    };
    beginFromStackFrame();
    tr.status = BlynkTransportStatus::Disconnected;
    client.tick(makeOnlineNetwork(), {SystemState::Idle, {}}, true);
    TEST_ASSERT_EQUAL_STRING("TMPL6STACK99", tr.lastTemplateId.c_str());
    TEST_ASSERT_EQUAL_STRING("stack-frame-token-99", tr.lastAuthToken.c_str());
}

inline void test_v0_to_v14_independent_mapping_oracle_all_9_combinations_and_absent_invalid_fields() {
    const MaturityCategory maturities[] = {
        MaturityCategory::Mentah, MaturityCategory::SetengahMatang, MaturityCategory::Matang
    };
    const SizeCategory sizes[] = {
        SizeCategory::Kecil, SizeCategory::Sedang, SizeCategory::Besar
    };

    // 1. All 9 valid (Maturity x Size) combinations verified against independent oracle!
    uint32_t cid = 1u;
    for (MaturityCategory m : maturities) {
        for (SizeCategory s : sizes) {
            auto st = makeStampedSuccessEvent(cid, 10'000u + cid * 1'000u, m, s, true, 1797163200LL + cid);
            SortingCountersSnapshot cnt{cid, cid + 1u, cid + 2u, 0u};
            SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};
            BlynkWriteBatch batch{};
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                                    static_cast<uint8_t>(buildEventTelemetryBatch(st, cnt, live, false, batch)));
            TEST_ASSERT_EQUAL_UINT8(14u, batch.count);
            assertBatchMatchesIndependentOracle(st, cnt, live, false, batch);

            // Spot-check locked business rule: Matang + Kecil -> W3 (2) + Kecil + Ekonomis.
            if (m == MaturityCategory::Matang && s == SizeCategory::Kecil) {
                TEST_ASSERT_EQUAL_INT32(2, findPinInBatch(batch, BlynkPins::kMaturityCategoryId)->intValue);
                TEST_ASSERT_EQUAL_STRING("Kecil", findPinInBatch(batch, BlynkPins::kSizeCategory)->stringValue);
                TEST_ASSERT_EQUAL_STRING("Ekonomis", findPinInBatch(batch, BlynkPins::kBusinessGrade)->stringValue);
            }
            ++cid;
        }
    }

    // 2. Absent color & size (e.g., Rejected/Fault before measurement): V0, V5, V6, V1 OMITTED (never 0!), S2:NA.
    {
        CycleOutcome faultBefore{};
        faultBefore.cycleId = 20u;
        faultBefore.uptimeMs = 25'000u;
        faultBefore.disposition = CycleDisposition::Fault;
        faultBefore.reason = CycleReason::Sensor;
        SortingEventRecord ev{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(faultBefore, ev)));
        StampedEventRecord st{};
        st.stage11Event = ev;
        st.stampedRecord = ev.record;
        st.timestamp.source = TimestampSource::UptimeOnly;
        st.timestamp.eventUptimeMs = 25'000u;

        SortingCountersSnapshot cnt{2u, 3u, 4u, 1u};
        SystemLiveStatus live{SystemState::Fault, {}};
        BlynkWriteBatch batch{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                                static_cast<uint8_t>(buildEventTelemetryBatch(st, cnt, live, false, batch)));
        TEST_ASSERT_EQUAL_UINT8(10u, batch.count);  // 14 - 4 absent measurement pins (V0,V5,V6,V1)
        TEST_ASSERT_NULL(findPinInBatch(batch, BlynkPins::kRed));
        TEST_ASSERT_NULL(findPinInBatch(batch, BlynkPins::kGreen));
        TEST_ASSERT_NULL(findPinInBatch(batch, BlynkPins::kBlue));
        TEST_ASSERT_NULL(findPinInBatch(batch, BlynkPins::kDiameterCm));
        const auto* wSrv = findPinInBatch(batch, BlynkPins::kServoStatus);
        const auto* wLog = findPinInBatch(batch, BlynkPins::kEventLog);
        const auto* wSys = findPinInBatch(batch, BlynkPins::kSystemStatus);
        const auto* wLed = findPinInBatch(batch, BlynkPins::kSystemReadyIndicator);
        TEST_ASSERT_NOT_NULL(wSrv);
        TEST_ASSERT_NOT_NULL(wLog);
        TEST_ASSERT_NOT_NULL(wSys);
        TEST_ASSERT_NOT_NULL(wLed);
        TEST_ASSERT_NOT_NULL(std::strstr(wSrv->stringValue, "S2:NA"));
        TEST_ASSERT_NOT_NULL(std::strstr(wLog->stringValue, "UP:25000ms"));
        TEST_ASSERT_NOT_NULL(std::strstr(wLog->stringValue, "FLT"));
        TEST_ASSERT_NOT_NULL(std::strstr(wLog->stringValue, "EX:0"));
        TEST_ASSERT_EQUAL_STRING("FAULT", wSys->stringValue);
        TEST_ASSERT_EQUAL_INT32(0, wLed->intValue);
        assertBatchMatchesIndependentOracle(st, cnt, live, false, batch);

        // Status sync batch must carry exact single-source counters (never invalidCount as Matang!).
        BlynkWriteBatch syncBatch{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                                static_cast<uint8_t>(buildStatusSyncBatch({3u, 4u, 5u, 99u}, {SystemState::Idle, makeAllGatesReady()}, false, syncBatch)));
        TEST_ASSERT_EQUAL_UINT8(5u, syncBatch.count);
        const auto* sW1 = findPinInBatch(syncBatch, BlynkPins::kMentahCounter);
        const auto* sW2 = findPinInBatch(syncBatch, BlynkPins::kSetengahMatangCounter);
        const auto* sW3 = findPinInBatch(syncBatch, BlynkPins::kMatangCounter);
        TEST_ASSERT_NOT_NULL(sW1);
        TEST_ASSERT_NOT_NULL(sW2);
        TEST_ASSERT_NOT_NULL(sW3);
        TEST_ASSERT_EQUAL_INT32(3, sW1->intValue);
        TEST_ASSERT_EQUAL_INT32(4, sW2->intValue);
        TEST_ASSERT_EQUAL_INT32(5, sW3->intValue);
    }

    // 3. Fault AFTER confirmed chamber exit preserves EX:1 and valid commanded servo info.
    {
        auto out = event_log_test::makeValidSuccessOutcome(21u, 21u, 26'000u, MaturityCategory::Mentah, SizeCategory::Besar);
        out.disposition = CycleDisposition::Fault;
        out.reason = CycleReason::Actuator;
        out.chamberExit = true;
        SortingEventRecord ev{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(out, ev)));
        StampedEventRecord st{};
        st.stage11Event = ev;
        st.stampedRecord = ev.record;
        st.timestamp.source = TimestampSource::UptimeOnly;
        st.timestamp.eventUptimeMs = 26'000u;

        BlynkWriteBatch batch{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                                static_cast<uint8_t>(buildEventTelemetryBatch(st, {3u, 3u, 4u, 1u}, {SystemState::Fault, {}}, false, batch)));
        const auto* wLogAfter = findPinInBatch(batch, BlynkPins::kEventLog);
        TEST_ASSERT_NOT_NULL(wLogAfter);
        TEST_ASSERT_NOT_NULL(std::strstr(wLogAfter->stringValue, "EX:1"));
        assertBatchMatchesIndependentOracle(st, {3u, 3u, 4u, 1u}, {SystemState::Fault, {}}, false, batch);
    }

    // 4. Reject invalid numeric data: NaN, +Inf, -Inf, <= 0, > 150 mm, counter > INT32_MAX, invalid enum.
    {
        auto badNan = makeStampedSuccessEvent(30u, 30'000u);
        badNan.stage11Event.record.measurement.size.estimatedDiameterMm = std::numeric_limits<float>::quiet_NaN();
        BlynkWriteBatch b{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::InvalidPayload),
                                static_cast<uint8_t>(buildEventTelemetryBatch(badNan, {}, {SystemState::Idle, {}}, false, b)));
    }
    {
        auto badInf = makeStampedSuccessEvent(31u, 31'000u);
        badInf.stage11Event.record.measurement.size.estimatedDiameterMm = std::numeric_limits<float>::infinity();
        BlynkWriteBatch b{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::InvalidPayload),
                                static_cast<uint8_t>(buildEventTelemetryBatch(badInf, {}, {SystemState::Idle, {}}, false, b)));
    }
    {
        auto badRange = makeStampedSuccessEvent(32u, 32'000u);
        badRange.stage11Event.record.measurement.size.estimatedDiameterMm = 150.1f;
        BlynkWriteBatch b{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::InvalidPayload),
                                static_cast<uint8_t>(buildEventTelemetryBatch(badRange, {}, {SystemState::Idle, {}}, false, b)));
    }
    {
        auto good = makeStampedSuccessEvent(33u, 33'000u);
        SortingCountersSnapshot hugeCnt{static_cast<uint32_t>(std::numeric_limits<int32_t>::max()) + 1u, 0u, 0u, 0u};
        BlynkWriteBatch b{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::InvalidPayload),
                                static_cast<uint8_t>(buildEventTelemetryBatch(good, hugeCnt, {SystemState::Idle, {}}, false, b)));
    }
    {
        auto good = makeStampedSuccessEvent(34u, 34'000u);
        BlynkWriteBatch b{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::InvalidPayload),
                                static_cast<uint8_t>(buildEventTelemetryBatch(good, {}, {static_cast<SystemState>(99u), {}}, false, b)));
    }
}

inline void test_connection_lifecycle_wifi_dependency_auth_fail_timeout_backoff_and_teardown() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient client(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.begin(makeValidCloudConfig())));

    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};

    // 1. WiFi unavailable -> WaitingForWifi, zero connect attempts!
    client.tick(makeOfflineNetwork(), live, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkConnectionState::WaitingForWifi),
                            static_cast<uint8_t>(client.status().blynkState));
    TEST_ASSERT_FALSE(client.status().wifiConnected);
    TEST_ASSERT_FALSE(client.status().blynkConnected);
    TEST_ASSERT_EQUAL_UINT(0u, tr.beginCalls);

    // 2. WiFi connected != Blynk connected! Starts connect attempt #1.
    const auto onlineNet = makeOnlineNetwork(true);
    auto r1 = client.tick(onlineNet, live, true);
    TEST_ASSERT_TRUE(r1.stateTransitioned);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkConnectionState::Connecting),
                            static_cast<uint8_t>(client.status().blynkState));
    TEST_ASSERT_TRUE(client.status().wifiConnected);
    TEST_ASSERT_FALSE(client.status().blynkConnected);
    TEST_ASSERT_EQUAL_UINT(1u, tr.beginCalls);

    // Stale attemptId ignored!
    tr.status = BlynkTransportStatus::InvalidToken;
    tr.overrideAttemptId = 999u;
    clk.advanceMs(500u);
    client.tick(onlineNet, live, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkConnectionState::Connecting),
                            static_cast<uint8_t>(client.status().blynkState));
    TEST_ASSERT_EQUAL_UINT32(1u, client.status().staleCallbackCount);
    tr.overrideAttemptId.reset();
    tr.status = BlynkTransportStatus::Connecting;

    // Timeout at 5,000 ms -> aborts attempt and enters 15 s backoff.
    clk.advanceMs(4'500u);
    client.tick(onlineNet, live, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkConnectionState::BackoffWait),
                            static_cast<uint8_t>(client.status().blynkState));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkFailureReason::ConnectTimeout),
                            static_cast<uint8_t>(client.status().lastFailure));
    TEST_ASSERT_EQUAL_UINT(1u, tr.abortCalls);
    TEST_ASSERT_EQUAL_UINT32(15'000u, client.status().currentBackoffMs);

    // Polling during backoff issues ZERO reconnect attempts.
    for (unsigned i = 0; i < 10u; ++i) {
        clk.advanceMs(1'000u);
        client.tick(onlineNet, live, true);
    }
    TEST_ASSERT_EQUAL_UINT(1u, tr.beginCalls);

    // Attempt #2 after 15 s -> ConnectFailed -> 30 s backoff.
    clk.advanceMs(5'000u);
    tr.status = BlynkTransportStatus::Connecting;
    client.tick(onlineNet, live, true);
    TEST_ASSERT_EQUAL_UINT(2u, tr.beginCalls);
    tr.status = BlynkTransportStatus::ConnectFailed;
    clk.advanceMs(100u);
    client.tick(onlineNet, live, true);
    TEST_ASSERT_EQUAL_UINT32(30'000u, client.status().currentBackoffMs);

    // Attempt #3 after 30 s -> InvalidToken -> AuthFailed (halts auto-retry spam!).
    clk.advanceMs(30'000u);
    tr.status = BlynkTransportStatus::Connecting;
    client.tick(onlineNet, live, true);
    TEST_ASSERT_EQUAL_UINT(3u, tr.beginCalls);
    tr.status = BlynkTransportStatus::InvalidToken;
    clk.advanceMs(100u);
    client.tick(onlineNet, live, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkConnectionState::AuthFailed),
                            static_cast<uint8_t>(client.status().blynkState));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkFailureReason::AuthInvalidToken),
                            static_cast<uint8_t>(client.status().lastFailure));
    TEST_ASSERT_EQUAL_UINT32(1u, client.status().authFailureCount);
    clk.advanceMs(120'000u);
    client.tick(onlineNet, live, true);
    TEST_ASSERT_EQUAL_UINT(3u, tr.beginCalls);  // Still halted!

    // Explicit requestReconnect() recovers from AuthFailed and connects cleanly!
    client.requestReconnect();
    tr.status = BlynkTransportStatus::Connecting;
    client.tick(onlineNet, live, true);
    TEST_ASSERT_EQUAL_UINT(4u, tr.beginCalls);
    tr.status = BlynkTransportStatus::Connected;
    clk.advanceMs(100u);
    client.tick(onlineNet, live, true);
    TEST_ASSERT_TRUE(client.status().blynkConnected);
    TEST_ASSERT_TRUE(client.status().statusSyncPending);
    TEST_ASSERT_EQUAL_UINT32(0u, client.status().consecutiveFailures);

    // Explicit requestDisconnect() holds Disconnected across tick(true) until requestReconnect().
    const unsigned abortsBeforeDisc = tr.abortCalls;
    client.requestDisconnect();
    TEST_ASSERT_EQUAL_UINT(abortsBeforeDisc + 1u, tr.abortCalls);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkConnectionState::Disconnected),
                            static_cast<uint8_t>(client.status().blynkState));
    const unsigned beginsBeforeHold = tr.beginCalls;
    for (unsigned i = 0; i < 4u; ++i) {
        clk.advanceMs(20'000u);
        client.tick(onlineNet, live, true);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkConnectionState::Disconnected),
                                static_cast<uint8_t>(client.status().blynkState));
    }
    TEST_ASSERT_EQUAL_UINT(beginsBeforeHold, tr.beginCalls);

    // Reconnect then reset() -> aborts active connection cleanly.
    client.requestReconnect();
    tr.status = BlynkTransportStatus::Connecting;
    client.tick(onlineNet, live, true);
    const unsigned abortsBeforeReset = tr.abortCalls;
    client.reset();
    TEST_ASSERT_EQUAL_UINT(abortsBeforeReset + 1u, tr.abortCalls);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkConnectionState::Uninitialized),
                            static_cast<uint8_t>(client.status().blynkState));
    assertCloudSnapshotInvariants(client.status());
}

inline void test_rate_limiting_mid_batch_disconnect_partial_write_retry_and_delivery_honesty() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient client(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.begin(makeValidCloudConfig())));

    const auto onlineNet = makeOnlineNetwork(true);
    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};

    // Connect Blynk and drain initial 5-pin status sync cleanly (1 write per >= 100 ms!).
    client.tick(onlineNet, live, true);
    tr.status = BlynkTransportStatus::Connected;
    clk.advanceMs(100u);
    client.tick(onlineNet, live, true);
    TEST_ASSERT_TRUE(client.status().blynkConnected);

    // Drain initial 5-pin status sync while asserting strict >= 100 ms spacing.
    for (unsigned i = 0; i < 20u && client.status().statusSyncPending; ++i) {
        clk.advanceMs(50u);
        const auto res = client.tick(onlineNet, live, true);
        TEST_ASSERT_TRUE(res.writesSubmittedThisTick <= 1u);
    }
    TEST_ASSERT_FALSE(client.status().statusSyncPending);
    TEST_ASSERT_EQUAL_UINT32(5u, client.status().submittedWriteCount);
    // Standard Blynk.virtualWrite() NEVER confirms cloud delivery!
    TEST_ASSERT_FALSE(client.status().deliveryConfirmationSupported);
    TEST_ASSERT_EQUAL_UINT32(0u, client.status().confirmedDeliveryCount);
    tr.writes.clear();

    // Submit 14-pin event batch and inject write failure on the 6th write (mid-batch!).
    const auto ev1 = makeStampedSuccessEvent(1u, clk.nowMs(), MaturityCategory::Matang, SizeCategory::Besar, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.submitCycleEvent(ev1, {1u, 2u, 3u, 0u}, live)));
    TEST_ASSERT_TRUE(client.hasPendingEvent());

    // Rapid 10 ms ticks MUST rate-limit (at most 1 write per >= 100 ms!).
    tr.failOnWriteNumber = static_cast<int>(tr.writeCalls) + 6;  // Fail on 6th write of this batch
    for (unsigned i = 0; i < 80u && client.status().blynkConnected; ++i) {
        clk.advanceMs(10u);
        client.tick(onlineNet, live, true);
    }
    // Partial failure occurred after 5 successful writes!
    TEST_ASSERT_FALSE(client.status().blynkConnected);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkConnectionState::BackoffWait),
                            static_cast<uint8_t>(client.status().blynkState));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkFailureReason::TransportWriteFailed),
                            static_cast<uint8_t>(client.status().lastFailure));
    TEST_ASSERT_EQUAL_UINT32(1u, client.status().partialBatchFailureCount);
    TEST_ASSERT_TRUE(client.hasPendingEvent());  // Event NOT dropped!
    TEST_ASSERT_EQUAL_UINT32(0u, client.status().submittedEventCount);  // NOT falsely claimed complete!
    TEST_ASSERT_EQUAL_UINT(5u, tr.writes.size());

    // Verify >= 100 ms rate spacing between every consecutive recorded write.
    for (std::size_t i = 1u; i < tr.writes.size(); ++i) {
        TEST_ASSERT_TRUE((tr.writes[i].uptimeMs - tr.writes[i - 1u].uptimeMs) >= 100u);
    }

    // Reconnect after 15 s backoff: reconnect syncs 5 status pins AND resumes remaining 9 event pins cleanly (0 duplicate V11!).
    tr.failOnWriteNumber = -1;
    clk.advanceMs(15'000u);
    tr.status = BlynkTransportStatus::Connecting;
    client.tick(onlineNet, live, true);
    tr.status = BlynkTransportStatus::Connected;
    clk.advanceMs(100u);
    client.tick(onlineNet, live, true);
    TEST_ASSERT_TRUE(client.status().blynkConnected);
    TEST_ASSERT_TRUE(client.status().statusSyncPending);

    for (unsigned i = 0; i < 40u && (client.hasPendingEvent() || client.status().statusSyncPending); ++i) {
        clk.advanceMs(100u);
        client.tick(onlineNet, live, true);
    }
    TEST_ASSERT_FALSE(client.hasPendingEvent());
    TEST_ASSERT_FALSE(client.status().statusSyncPending);
    TEST_ASSERT_EQUAL_UINT32(1u, client.status().submittedEventCount);
    TEST_ASSERT_EQUAL_UINT32(1u, client.status().lastSubmittedCycleId);
    // Count V11 Terminal Event Log writes across the entire failed+resumed sequence: STRICTLY 1!
    unsigned v11Writes = 0u;
    for (const auto& rw : tr.writes) {
        if (rw.write.vpin == BlynkPins::kEventLog) {
            ++v11Writes;
        }
    }
    TEST_ASSERT_EQUAL_UINT(1u, v11Writes);
    assertCloudSnapshotInvariants(client.status());
}

inline void test_pending_event_anti_overwrite_duplicate_rejection_and_stage15_handover() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient client(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.begin(makeValidCloudConfig())));

    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};

    // 1. Submit event #1 while offline -> held in pending slot.
    const auto ev1 = makeStampedSuccessEvent(10u, 1'000u, MaturityCategory::Mentah, SizeCategory::Kecil, false);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.submitCycleEvent(ev1, {1u, 0u, 0u, 0u}, live)));
    TEST_ASSERT_TRUE(client.hasPendingEvent());

    // 2. Latest-state update MUST NOT overwrite pending per-fruit event #1!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.updateLiveStatus({2u, 0u, 0u, 0u}, {SystemState::Hold, {}})));
    TEST_ASSERT_TRUE(client.hasPendingEvent());

    // 3. Submitting event #2 while #1 is pending MUST fail with PendingEventBusy and keep #1 intact!
    const auto ev2 = makeStampedSuccessEvent(11u, 2'000u, MaturityCategory::Matang, SizeCategory::Besar, false);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::PendingEventBusy),
                            static_cast<uint8_t>(client.submitCycleEvent(ev2, {1u, 0u, 1u, 0u}, live)));
    TEST_ASSERT_EQUAL_UINT32(1u, client.status().pendingBusyRejectCount);

    // 4. Explicit Stage 15 handover retrieves event #1 intact and frees the slot!
    const auto handed = client.takePendingEventForStage15Handover();
    TEST_ASSERT_TRUE(handed.has_value());
    TEST_ASSERT_EQUAL_UINT32(10u, handed->stamped.stage11Event.record.sequenceId);
    TEST_ASSERT_FALSE(client.hasPendingEvent());

    // 5. Re-submitting duplicate cycleId 10 or older cycleId 9 MUST be rejected!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::DuplicateEvent),
                            static_cast<uint8_t>(client.submitCycleEvent(ev1, {1u, 0u, 0u, 0u}, live)));
    const auto evOld = makeStampedSuccessEvent(9u, 900u, MaturityCategory::Mentah, SizeCategory::Kecil, false);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::DuplicateEvent),
                            static_cast<uint8_t>(client.submitCycleEvent(evOld, {1u, 0u, 0u, 0u}, live)));
    TEST_ASSERT_EQUAL_UINT32(2u, client.status().duplicateEventRejectCount);

    // 6. Now event #2 (cycleId 11) is accepted, and discardPendingEvent clears it explicitly.
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.submitCycleEvent(ev2, {1u, 0u, 1u, 0u}, live)));
    client.discardPendingEvent();
    TEST_ASSERT_FALSE(client.hasPendingEvent());

    // 7. Stage 15 offline queue remains honestly deferred.
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::DeferredToStage15),
                            static_cast<uint8_t>(client.enqueueOfflineRecord(ev2.stampedRecord)));
}

inline void test_remote_v4_auto_mode_safety_all_local_gates_retained_and_stale_commands() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient client(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.begin(makeValidCloudConfig())));

    const auto onlineNet = makeOnlineNetwork(true);
    const auto readyGates = makeAllGatesReady();

    // Disarmed default gates ALWAYS produce enabled=false even without remote pause!
    {
        const auto disarmedPerm = client.computeSorterPermission(LocalSafetyGates{});
        TEST_ASSERT_FALSE(disarmedPerm.enabled);
        TEST_ASSERT_FALSE(disarmedPerm.rehome);
        TEST_ASSERT_FALSE(disarmedPerm.gatePathClear);
        TEST_ASSERT_FALSE(disarmedPerm.downstreamClear);
    }

    // Connect Blynk (session 1).
    client.tick(onlineNet, {SystemState::Idle, readyGates}, true);
    tr.status = BlynkTransportStatus::Connected;
    clk.advanceMs(100u);
    client.tick(onlineNet, {SystemState::Idle, readyGates}, true);
    const uint32_t sess1 = client.status().activeSessionId;
    TEST_ASSERT_TRUE(sess1 != 0u);

    // 1. V4 = 0 (Pause) is ALWAYS honored (fail-safe), setting enabled=false, stop=true.
    tr.incomingCommands.push({BlynkPins::kAutoMode, 0, sess1, 1u, true});  // Even retained pause is fail-safe!
    clk.advanceMs(100u);
    auto rPause = client.tick(onlineNet, {SystemState::Idle, readyGates}, true);
    TEST_ASSERT_TRUE(rPause.commandReceivedThisTick);
    TEST_ASSERT_TRUE(rPause.commandAcceptedThisTick);
    TEST_ASSERT_TRUE(client.isRemotePaused());
    const auto pausedPerm = client.computeSorterPermission(readyGates);
    TEST_ASSERT_FALSE(pausedPerm.enabled);
    TEST_ASSERT_TRUE(pausedPerm.stop);

    // 2. Stale/retained V4 = 1 MUST be rejected (StaleCommand)!
    uint32_t seq = 2u;
    tr.incomingCommands.push({BlynkPins::kAutoMode, 1, sess1, seq++, true});  // retained = true!
    clk.advanceMs(100u);
    auto rRetained = client.tick(onlineNet, {SystemState::Idle, readyGates}, true);
    TEST_ASSERT_TRUE(rRetained.commandReceivedThisTick);
    TEST_ASSERT_FALSE(rRetained.commandAcceptedThisTick);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkCommandRejectReason::StaleCommand),
                            static_cast<uint8_t>(client.lastCommandRejectReason()));
    TEST_ASSERT_TRUE(client.isRemotePaused());

    // 3. Wrong sessionId, duplicate/older commandSeq, invalid pin, invalid value ALL rejected!
    tr.incomingCommands.push({BlynkPins::kAutoMode, 1, sess1 + 99u, seq++, false});
    clk.advanceMs(100u);
    client.tick(onlineNet, {SystemState::Idle, readyGates}, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkCommandRejectReason::StaleCommand),
                            static_cast<uint8_t>(client.lastCommandRejectReason()));

    tr.incomingCommands.push({BlynkPins::kAutoMode, 1, sess1, 1u, false});  // Replayed seq 1!
    clk.advanceMs(100u);
    client.tick(onlineNet, {SystemState::Idle, readyGates}, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkCommandRejectReason::StaleCommand),
                            static_cast<uint8_t>(client.lastCommandRejectReason()));

    tr.incomingCommands.push({BlynkPins::kRed, 1, sess1, seq++, false});  // Wrong pin!
    clk.advanceMs(100u);
    client.tick(onlineNet, {SystemState::Idle, readyGates}, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkCommandRejectReason::InvalidPin),
                            static_cast<uint8_t>(client.lastCommandRejectReason()));

    tr.incomingCommands.push({BlynkPins::kAutoMode, 2, sess1, seq++, false});  // Out-of-range value!
    clk.advanceMs(100u);
    client.tick(onlineNet, {SystemState::Idle, readyGates}, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkCommandRejectReason::InvalidValue),
                            static_cast<uint8_t>(client.lastCommandRejectReason()));

    // 4. Every single local safety gate blocks live non-retained V4 = 1 with explicit reason!
    auto checkGateRejection = [&](LocalSafetyGates g, BlynkCommandRejectReason expectedReason) {
        tr.incomingCommands.push({BlynkPins::kAutoMode, 1, sess1, seq++, false});
        clk.advanceMs(100u);
        auto r = client.tick(onlineNet, {SystemState::Idle, g}, true);
        TEST_ASSERT_FALSE(r.commandAcceptedThisTick);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(expectedReason),
                                static_cast<uint8_t>(client.lastCommandRejectReason()));
        TEST_ASSERT_TRUE(client.isRemotePaused());
        TEST_ASSERT_FALSE(client.computeSorterPermission(g).enabled);
    };
    { auto g = readyGates; g.productionArmed = false; checkGateRejection(g, BlynkCommandRejectReason::DisarmedProduction); }
    { auto g = readyGates; g.timingGateClosed = false; checkGateRejection(g, BlynkCommandRejectReason::TimingGateOpen); }
    { auto g = readyGates; g.calibrationReady = false; checkGateRejection(g, BlynkCommandRejectReason::CalibrationNotReady); }
    { auto g = readyGates; g.modelReady = false; checkGateRejection(g, BlynkCommandRejectReason::ModelNotReady); }
    { auto g = readyGates; g.hardwareFaultActive = true; checkGateRejection(g, BlynkCommandRejectReason::HardwareFaultActive); }
    { auto g = readyGates; g.staleCycleActive = true; checkGateRejection(g, BlynkCommandRejectReason::LocalGateBlocked); }
    { auto g = readyGates; g.localStopRequested = true; checkGateRejection(g, BlynkCommandRejectReason::LocalGateBlocked); }
    { auto g = readyGates; g.rehomeAuthorized = false; checkGateRejection(g, BlynkCommandRejectReason::RehomeNotAuthorized); }
    { auto g = readyGates; g.gatePathClear = false; checkGateRejection(g, BlynkCommandRejectReason::ClearanceNotConfirmed); }
    { auto g = readyGates; g.downstreamClear = false; checkGateRejection(g, BlynkCommandRejectReason::ClearanceNotConfirmed); }

    // 5. Fresh live V4 = 1 when ALL local gates pass -> accepted!
    tr.incomingCommands.push({BlynkPins::kAutoMode, 1, sess1, seq++, false});
    clk.advanceMs(100u);
    auto rResume = client.tick(onlineNet, {SystemState::Idle, readyGates}, true);
    TEST_ASSERT_TRUE(rResume.commandAcceptedThisTick);
    TEST_ASSERT_FALSE(client.isRemotePaused());
    const auto resumedPerm = client.computeSorterPermission(readyGates);
    TEST_ASSERT_TRUE(resumedPerm.enabled);
    TEST_ASSERT_FALSE(resumedPerm.stop);
    TEST_ASSERT_TRUE(resumedPerm.rehome);
    TEST_ASSERT_TRUE(resumedPerm.gatePathClear);
    TEST_ASSERT_TRUE(resumedPerm.downstreamClear);
}

inline void test_monotonic_rollover_clock_regression_timing_overrun_and_allow_io_gating() {
    VirtualClock clk;
    constexpr uint32_t kStart = std::numeric_limits<uint32_t>::max() - 3'000u;
    clk.setMs(kStart);
    FakeBlynkTransport tr{&clk};
    CloudClient client(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.begin(makeValidCloudConfig())));

    const auto onlineNet = makeOnlineNetwork(true);
    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};

    // 1. allowNetworkIo == false issues ZERO transport calls.
    auto rNoIo = client.tick(onlineNet, live, false);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok), static_cast<uint8_t>(rNoIo.error));
    TEST_ASSERT_EQUAL_UINT(0u, tr.beginCalls);

    // 2. Timing overrun (> 4,000 us) on beginConnect is reported cleanly.
    tr.beginCostUs = 4'200u;
    auto rOv = client.tick(onlineNet, live, true);
    TEST_ASSERT_TRUE(rOv.timingOverrun);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::TimingOverrun), static_cast<uint8_t>(rOv.error));
    TEST_ASSERT_EQUAL_UINT32(1u, client.status().timingOverrunCount);
    tr.beginCostUs = 60u;

    // 3. 1 ms backward clock regression during Connecting MUST NOT trigger spurious timeout!
    const uint32_t savedMs = clk.nowMs();
    clk.setMs(savedMs - 1u);
    client.tick(onlineNet, live, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkConnectionState::Connecting),
                            static_cast<uint8_t>(client.status().blynkState));
    TEST_ASSERT_EQUAL_UINT(0u, tr.abortCalls);
    clk.setMs(savedMs);

    // 4. Advance across uint32_t rollover to exact 5,000 ms connect timeout -> BackoffWait (15 s).
    clk.advanceMs(5'000u);
    client.tick(onlineNet, live, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkConnectionState::BackoffWait),
                            static_cast<uint8_t>(client.status().blynkState));
    const unsigned beginsBefore = tr.beginCalls;
    clk.advanceMs(14'999u);
    client.tick(onlineNet, live, true);
    TEST_ASSERT_EQUAL_UINT(beginsBefore, tr.beginCalls);
    clk.advanceMs(1u);
    tr.status = BlynkTransportStatus::Connecting;
    client.tick(onlineNet, live, true);
    TEST_ASSERT_EQUAL_UINT(beginsBefore + 1u, tr.beginCalls);

    // 5. Connect, then verify: (a) stale Connected poll skips pollCommand & writePin;
    // (b) midElapsedUs > 4,000 us skips pollCommand & writePin!
    tr.status = BlynkTransportStatus::Connected;
    clk.advanceMs(100u);
    client.tick(onlineNet, live, true);
    TEST_ASSERT_TRUE(client.status().blynkConnected);

    const unsigned cmdBefore = tr.pollCmdCalls;
    const unsigned wrBefore = tr.writeCalls;
    tr.overrideAttemptId = 888u;
    clk.advanceMs(200u);
    client.tick(onlineNet, live, true);
    TEST_ASSERT_EQUAL_UINT(cmdBefore, tr.pollCmdCalls);
    TEST_ASSERT_EQUAL_UINT(wrBefore, tr.writeCalls);
    tr.overrideAttemptId.reset();

    tr.pollStatusCostUs = 4'050u;
    clk.advanceMs(200u);
    const auto midOv = client.tick(onlineNet, live, true);
    TEST_ASSERT_TRUE(midOv.timingOverrun);
    TEST_ASSERT_EQUAL_UINT(cmdBefore, tr.pollCmdCalls);
    TEST_ASSERT_EQUAL_UINT(wrBefore, tr.writeCalls);
    tr.pollStatusCostUs = 15u;
}

inline void test_exhaustive_small_domain_blynk_connection_and_v4_safety_matrices() {
    // Part A: Exhaustive Blynk connection Cartesian matrix:
    // 4 states x 5 transport statuses x 2 wifiConnected x 2 allowIo x 2 boundary x 2 stale = 320 cases!
    const BlynkConnectionState states[] = {
        BlynkConnectionState::WaitingForWifi,
        BlynkConnectionState::BackoffWait,
        BlynkConnectionState::Connecting,
        BlynkConnectionState::Connected
    };
    const BlynkTransportStatus tStatuses[] = {
        BlynkTransportStatus::Disconnected,
        BlynkTransportStatus::Connecting,
        BlynkTransportStatus::Connected,
        BlynkTransportStatus::InvalidToken,
        BlynkTransportStatus::ConnectFailed
    };

    unsigned connCases = 0u;
    for (BlynkConnectionState initState : states) {
        for (BlynkTransportStatus ts : tStatuses) {
            for (int wifiOn = 0; wifiOn <= 1; ++wifiOn) {
                for (int allowIo = 0; allowIo <= 1; ++allowIo) {
                    for (int atBound = 0; atBound <= 1; ++atBound) {
                        for (int stale = 0; stale <= 1; ++stale) {
                            VirtualClock clk;
                            clk.setMs(1'000u);
                            FakeBlynkTransport tr{&clk};
                            CloudClient client(clk.port(), tr.port());
                            auto cfg = makeValidCloudConfig();
                            cfg.policy.connectTimeoutMs = 1'000u;
                            cfg.policy.initialBackoffMs = 2'000u;
                            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                                                    static_cast<uint8_t>(client.begin(cfg)));
                            ReferenceBlynkOracle oracle;
                            oracle.init(cfg, clk.nowMs());

                            const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};
                            auto drive = [&](const NetworkStatusSnapshot& net, bool io) {
                                const uint32_t tms = clk.nowMs();
                                const auto trSnap = tr;
                                const auto r = client.tick(net, live, io);
                                oracle.step(tms, net, live, io, trSnap, false, {}, r.elapsedUs);
                                oracle.assertMatches(client.status(), tr.abortCalls);
                            };

                            const auto onNet = makeOnlineNetwork(true);
                            if (initState == BlynkConnectionState::Connecting) {
                                tr.status = BlynkTransportStatus::Connecting;
                                drive(onNet, true);
                                clk.advanceMs(atBound ? 1'000u : 500u);
                            } else if (initState == BlynkConnectionState::BackoffWait) {
                                tr.acceptBegin = false;
                                drive(onNet, true);
                                tr.acceptBegin = true;
                                clk.advanceMs(atBound ? 2'000u : 1'000u);
                            } else if (initState == BlynkConnectionState::Connected) {
                                tr.status = BlynkTransportStatus::Connecting;
                                drive(onNet, true);
                                tr.status = BlynkTransportStatus::Connected;
                                clk.advanceMs(100u);
                                drive(onNet, true);
                                clk.advanceMs(atBound ? 100u : 20u);
                            } else {
                                clk.advanceMs(atBound ? 1'000u : 100u);
                            }
                            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(initState),
                                                    static_cast<uint8_t>(client.status().blynkState));

                            tr.status = ts;
                            tr.overrideAttemptId = stale ? std::optional<uint32_t>(777'777u) : std::nullopt;
                            drive(wifiOn ? onNet : makeOfflineNetwork(), allowIo != 0);
                            assertCloudSnapshotInvariants(client.status());
                            ++connCases;
                        }
                    }
                }
            }
        }
    }
    TEST_ASSERT_EQUAL_UINT(320u, connCases);

    // Part B: Exhaustive V4 safety-gate bitmask check (2^5 key gates x 2 retained x 2 val = 128 cases).
    unsigned v4Cases = 0u;
    for (unsigned mask = 0u; mask < 32u; ++mask) {
        for (int retained = 0; retained <= 1; ++retained) {
            for (int val = 0; val <= 1; ++val) {
                VirtualClock clk;
                clk.setMs(1'000u);
                FakeBlynkTransport tr{&clk};
                CloudClient client(clk.port(), tr.port());
                TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                                        static_cast<uint8_t>(client.begin(makeValidCloudConfig())));
                LocalSafetyGates g = makeAllGatesReady();
                g.productionArmed = (mask & 1u) != 0u;
                g.calibrationReady = (mask & 2u) != 0u;
                g.modelReady = (mask & 4u) != 0u;
                g.hardwareFaultActive = (mask & 8u) == 0u;  // bit 3 = 1 means no fault
                g.downstreamClear = (mask & 16u) != 0u;

                const auto onNet = makeOnlineNetwork(true);
                client.tick(onNet, {SystemState::Idle, g}, true);
                tr.status = BlynkTransportStatus::Connected;
                clk.advanceMs(100u);
                client.tick(onNet, {SystemState::Idle, g}, true);
                const uint32_t sess = client.status().activeSessionId;

                // Pause first so V4=1 attempts a real resume.
                tr.incomingCommands.push({BlynkPins::kAutoMode, 0, sess, 1u, false});
                clk.advanceMs(100u);
                client.tick(onNet, {SystemState::Idle, g}, true);

                tr.incomingCommands.push({BlynkPins::kAutoMode, val, sess, 2u, retained != 0});
                clk.advanceMs(100u);
                const auto r = client.tick(onNet, {SystemState::Idle, g}, true);
                const bool expectedAccept = (val == 0) || (!retained && mask == 31u);
                TEST_ASSERT_EQUAL(expectedAccept, r.commandAcceptedThisTick);
                TEST_ASSERT_EQUAL(expectedAccept && (val == 1), !client.isRemotePaused());
                if (!g.productionArmed) {
                    TEST_ASSERT_FALSE(client.computeSorterPermission(g).enabled);
                }
                ++v4Cases;
            }
        }
    }
    TEST_ASSERT_EQUAL_UINT(128u, v4Cases);
}

inline void test_fixed_seed_2000_step_randomized_fault_injection_against_reference_oracle() {
    uint32_t rng = 0xEC010014u;
    auto nextRand = [&]() -> uint32_t {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return rng;
    };

    VirtualClock clk;
    clk.setMs(std::numeric_limits<uint32_t>::max() - 8'000u);  // Cross rollover early
    FakeBlynkTransport tr{&clk};
    CloudClient client(clk.port(), tr.port());
    auto cfg = makeValidCloudConfig();
    cfg.policy.connectTimeoutMs = 2'000u;
    cfg.policy.initialBackoffMs = 3'000u;
    cfg.policy.maxBackoffMs = 12'000u;
    cfg.policy.minWriteIntervalMs = 100u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok), static_cast<uint8_t>(client.begin(cfg)));

    ReferenceBlynkOracle oracle;
    oracle.init(cfg, clk.nowMs());
    uint32_t cmdSeq = 1u;

    for (unsigned step = 0u; step < 2'000u; ++step) {
        const uint32_t dtMs = 20u + (nextRand() % 800u);
        clk.advanceMs(dtMs);

        const bool wifiOn = (nextRand() % 5u) != 0u;
        const auto net = wifiOn ? makeOnlineNetwork((nextRand() % 2u) == 0u) : makeOfflineNetwork(true);

        tr.acceptBegin = (nextRand() % 12u) != 0u;
        tr.acceptWrite = (nextRand() % 10u) != 0u;
        tr.beginCostUs = (nextRand() % 45u == 0u) ? 4'200u : 60u;
        tr.pollStatusCostUs = (nextRand() % 60u == 0u) ? 4'050u : 15u;
        tr.writeCostUs = (nextRand() % 50u == 0u) ? 4'100u : 80u;

        const uint32_t s = nextRand() % 100u;
        if (s < 45u) tr.status = BlynkTransportStatus::Connected;
        else if (s < 65u) tr.status = BlynkTransportStatus::Connecting;
        else if (s < 80u) tr.status = BlynkTransportStatus::Disconnected;
        else if (s < 93u) tr.status = BlynkTransportStatus::ConnectFailed;
        else tr.status = BlynkTransportStatus::InvalidToken;

        tr.overrideAttemptId = (nextRand() % 20u == 0u) ? std::optional<uint32_t>(999'999u) : std::nullopt;

        LocalSafetyGates gates = makeAllGatesReady();
        gates.productionArmed = (nextRand() % 4u) != 0u;
        gates.calibrationReady = (nextRand() % 6u) != 0u;
        gates.hardwareFaultActive = (nextRand() % 8u) == 0u;
        SystemLiveStatus live{gates.hardwareFaultActive ? SystemState::Fault : SystemState::Idle, gates};

        bool hasCmd = false;
        BlynkIncomingCommand cmd{};
        if (client.status().blynkConnected && (nextRand() % 5u == 0u)) {
            hasCmd = true;
            cmd.vpin = (nextRand() % 10u == 0u) ? BlynkPins::kRed : BlynkPins::kAutoMode;
            cmd.intValue = static_cast<int32_t>(nextRand() % 3u);  // 0, 1, or invalid 2
            cmd.sessionId = (nextRand() % 8u == 0u) ? 777'777u : client.status().activeSessionId;
            cmd.commandSeq = (nextRand() % 8u == 0u) ? 1u : ++cmdSeq;
            cmd.retained = (nextRand() % 4u == 0u);
            tr.incomingCommands.push(cmd);
        }

        const bool allowIo = (nextRand() % 5u) != 0u;
        const uint32_t tms = clk.nowMs();
        const auto trSnap = tr;
        const auto r = client.tick(net, live, allowIo);
        oracle.step(tms, net, live, allowIo, trSnap, hasCmd, cmd, r.elapsedUs);

        // Drain any unpolled command if tick skipped polling (e.g., not connected / overrun / allowIo=false).
        while (!tr.incomingCommands.empty()) {
            tr.incomingCommands.pop();
        }

        const auto st = client.status();
        assertCloudSnapshotInvariants(st);
        oracle.assertMatches(st, tr.abortCalls);
        if (r.timingOverrun) {
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::TimingOverrun),
                                    static_cast<uint8_t>(r.error));
        }
        if (!gates.productionArmed) {
            TEST_ASSERT_FALSE(client.computeSorterPermission(gates).enabled);
        }

        if (step % 250u == 235u) {
            client.requestDisconnect();
            oracle.onDisconnectReq();
            oracle.assertMatches(client.status(), tr.abortCalls);
        } else if (step % 250u == 245u) {
            client.requestReconnect();
            oracle.onReconnectReq();
            oracle.assertMatches(client.status(), tr.abortCalls);
        }
    }
}

// --- TDD RED regression tests for Pass-1 independent review findings ---

inline void test_remediation_c01_live_status_and_counters_never_clobbered_by_stale_batches() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient client(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.begin(makeValidCloudConfig())));

    // Proof A: Submit offline event #1 while Idle/Ready (V8=1, V7=READY, V14=1), then fault + counter advances to 2.
    const auto ev1 = makeStampedSuccessEvent(1u, 1'000u, MaturityCategory::Mentah, SizeCategory::Sedang, false);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.submitCycleEvent(ev1, {1u, 0u, 0u, 0u}, {SystemState::Idle, makeAllGatesReady()})));
    LocalSafetyGates faultGates = makeAllGatesReady();
    faultGates.hardwareFaultActive = true;
    const SystemLiveStatus faultLive{SystemState::Fault, faultGates};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.updateLiveStatus({2u, 0u, 0u, 0u}, faultLive)));

    // Reconnect and drain BOTH status sync AND pending event #1 while faultLive stays active.
    const auto onNet = makeOnlineNetwork(true);
    client.tick(onNet, faultLive, true);
    tr.status = BlynkTransportStatus::Connected;
    clk.advanceMs(100u);
    client.tick(onNet, faultLive, true);
    for (unsigned i = 0; i < 40u && (client.status().statusSyncPending || client.hasPendingEvent()); ++i) {
        clk.advanceMs(100u);
        client.tick(onNet, faultLive, true);
    }
    TEST_ASSERT_FALSE(client.hasPendingEvent());

    // Final writes for V7, V14, and V8 MUST NEVER regress to READY, V14=1, or V8=1!
    std::string lastV7;
    int32_t lastV14 = -1;
    int32_t lastV8 = -1;
    for (const auto& rw : tr.writes) {
        if (rw.write.vpin == BlynkPins::kSystemStatus) lastV7 = rw.write.stringValue;
        if (rw.write.vpin == BlynkPins::kSystemReadyIndicator) lastV14 = rw.write.intValue;
        if (rw.write.vpin == BlynkPins::kMentahCounter) lastV8 = rw.write.intValue;
    }
    TEST_ASSERT_EQUAL_STRING("FAULT", lastV7.c_str());
    TEST_ASSERT_EQUAL_INT32(0, lastV14);
    TEST_ASSERT_EQUAL_INT32(2, lastV8);

    // Proof B: Online V4=0 Pause mid-statusSync MUST reschedule sync and emit V14=0 (never stale V14=1)!
    tr.writes.clear();
    const SystemLiveStatus readyLive{SystemState::Idle, makeAllGatesReady()};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.updateLiveStatus({2u, 0u, 0u, 0u}, readyLive)));
    clk.advanceMs(100u);
    client.tick(onNet, readyLive, true);  // Sends idx 0 (V7="READY"); next would be idx 1 (V14=1)
    TEST_ASSERT_EQUAL_UINT(1u, tr.writes.size());
    TEST_ASSERT_EQUAL_UINT8(BlynkPins::kSystemStatus, tr.writes[0].write.vpin);

    // Inject V4=0 pause right before V14 would be sent.
    tr.incomingCommands.push({BlynkPins::kAutoMode, 0, client.status().activeSessionId, 1u, false});
    clk.advanceMs(100u);
    const auto rPause = client.tick(onNet, readyLive, true);
    TEST_ASSERT_TRUE(rPause.commandAcceptedThisTick);
    TEST_ASSERT_EQUAL_UINT8(0u, rPause.writesSubmittedThisTick);  // M-03: no write on cmd tick
    TEST_ASSERT_TRUE(client.status().statusSyncPending);

    // Drain remaining status sync -> V14 MUST be 0 (never 1)!
    for (unsigned i = 0; i < 10u && client.status().statusSyncPending; ++i) {
        clk.advanceMs(100u);
        client.tick(onNet, readyLive, true);
    }
    int32_t v14AfterPause = -1;
    for (const auto& rw : tr.writes) {
        if (rw.write.vpin == BlynkPins::kSystemReadyIndicator) {
            v14AfterPause = rw.write.intValue;
            TEST_ASSERT_EQUAL_INT32(0, rw.write.intValue);  // NEVER emitted 1!
        }
    }
    TEST_ASSERT_EQUAL_INT32(0, v14AfterPause);
    TEST_ASSERT_FALSE(client.status().statusSyncPending);

    // Proof C: V4=1 resume when statusSyncPending==false triggers sync (V14=1), then steady-state V4=0
    // when statusSyncPending==false MUST re-trigger statusSyncPending (V14=0)!
    tr.incomingCommands.push({BlynkPins::kAutoMode, 1, client.status().activeSessionId, 2u, false});
    clk.advanceMs(100u);
    TEST_ASSERT_TRUE(client.tick(onNet, readyLive, true).commandAcceptedThisTick);
    TEST_ASSERT_TRUE(client.status().statusSyncPending);
    for (unsigned i = 0; i < 10u && client.status().statusSyncPending; ++i) {
        clk.advanceMs(100u);
        client.tick(onNet, readyLive, true);
    }
    TEST_ASSERT_FALSE(client.status().statusSyncPending);

    tr.incomingCommands.push({BlynkPins::kAutoMode, 0, client.status().activeSessionId, 3u, false});
    clk.advanceMs(100u);
    TEST_ASSERT_TRUE(client.tick(onNet, readyLive, true).commandAcceptedThisTick);
    TEST_ASSERT_TRUE(client.status().statusSyncPending);
}

inline void test_remediation_c02_reconnect_new_session_accepts_v4_emergency_stop_seq_1() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient client(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.begin(makeValidCloudConfig())));

    const auto onNet = makeOnlineNetwork(true);
    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};

    // Session 1: accept commandSeq = 1..4.
    client.tick(onNet, live, true);
    tr.status = BlynkTransportStatus::Connected;
    clk.advanceMs(100u);
    client.tick(onNet, live, true);
    const uint32_t sess1 = client.status().activeSessionId;
    for (uint32_t s = 1u; s <= 4u; ++s) {
        tr.incomingCommands.push({BlynkPins::kAutoMode, (s % 2u == 1u) ? 0 : 1, sess1, s, false});
        clk.advanceMs(100u);
        const auto r = client.tick(onNet, live, true);
        TEST_ASSERT_TRUE(r.commandAcceptedThisTick);
    }
    TEST_ASSERT_FALSE(client.isRemotePaused());

    // Drop WiFi and reconnect -> Session 2 with fresh per-session commandSeq starting at 1!
    clk.advanceMs(100u);
    client.tick(makeOfflineNetwork(), live, true);
    clk.advanceMs(100u);
    tr.status = BlynkTransportStatus::Connecting;
    client.tick(onNet, live, true);
    tr.status = BlynkTransportStatus::Connected;
    clk.advanceMs(100u);
    client.tick(onNet, live, true);
    const uint32_t sess2 = client.status().activeSessionId;
    TEST_ASSERT_NOT_EQUAL(sess1, sess2);

    // Emergency V4=0 Stop on Session 2 with commandSeq=1 MUST be accepted immediately!
    tr.incomingCommands.push({BlynkPins::kAutoMode, 0, sess2, 1u, false});
    clk.advanceMs(100u);
    const auto rStop = client.tick(onNet, live, true);
    TEST_ASSERT_TRUE(rStop.commandAcceptedThisTick);
    TEST_ASSERT_TRUE(client.isRemotePaused());
}

inline void test_remediation_i03_reset_session_clears_stale_counters_and_resyncs_zero() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient client(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.begin(makeValidCloudConfig())));

    const auto onNet = makeOnlineNetwork(true);
    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};
    client.tick(onNet, live, true);
    tr.status = BlynkTransportStatus::Connected;
    clk.advanceMs(100u);
    client.tick(onNet, live, true);

    const auto ev1 = makeStampedSuccessEvent(1u, 1'000u, MaturityCategory::Mentah, SizeCategory::Sedang, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.submitCycleEvent(ev1, {5u, 3u, 2u, 0u}, live)));
    for (unsigned i = 0; i < 30u && (client.status().statusSyncPending || client.hasPendingEvent()); ++i) {
        clk.advanceMs(100u);
        client.tick(onNet, live, true);
    }
    tr.writes.clear();

    // Reset session while connected -> MUST schedule zero-counter resync and never publish stale {5,3,2}!
    client.resetSession();
    TEST_ASSERT_TRUE(client.status().statusSyncPending);
    for (unsigned i = 0; i < 10u && client.status().statusSyncPending; ++i) {
        clk.advanceMs(100u);
        client.tick(onNet, live, true);
    }
    int32_t syncedW1 = -1, syncedW2 = -1, syncedW3 = -1;
    for (const auto& rw : tr.writes) {
        if (rw.write.vpin == BlynkPins::kMentahCounter) syncedW1 = rw.write.intValue;
        if (rw.write.vpin == BlynkPins::kSetengahMatangCounter) syncedW2 = rw.write.intValue;
        if (rw.write.vpin == BlynkPins::kMatangCounter) syncedW3 = rw.write.intValue;
    }
    TEST_ASSERT_EQUAL_INT32(0, syncedW1);
    TEST_ASSERT_EQUAL_INT32(0, syncedW2);
    TEST_ASSERT_EQUAL_INT32(0, syncedW3);
}

inline void test_remediation_i04_bounded_timestamp_validation_and_observe_pipeline_guard() {
    // 1. Control-char injection in localIso (newline) rejected!
    {
        auto badNewline = makeStampedSuccessEvent(1u, 1'000u);
        std::memcpy(badNewline.timestamp.localIso, "2026-12-13\n12:00:00", 20u);
        BlynkWriteBatch b{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::InvalidPayload),
                                static_cast<uint8_t>(buildEventTelemetryBatch(badNewline, {}, {SystemState::Idle, {}}, false, b)));
    }
    // 2. Non-NUL-terminated 24-byte localIso safely rejected without OOB read!
    {
        auto badUnterm = makeStampedSuccessEvent(2u, 2'000u);
        std::memset(badUnterm.timestamp.localIso, 'A', sizeof(badUnterm.timestamp.localIso));
        BlynkWriteBatch b{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::InvalidPayload),
                                static_cast<uint8_t>(buildEventTelemetryBatch(badUnterm, {}, {SystemState::Idle, {}}, false, b)));
    }
    // 3. eventUptimeMs mismatch rejected!
    {
        auto badUptime = makeStampedSuccessEvent(3u, 3'000u);
        badUptime.timestamp.eventUptimeMs = 9'999u;
        BlynkWriteBatch b{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::InvalidPayload),
                                static_cast<uint8_t>(buildEventTelemetryBatch(badUptime, {}, {SystemState::Idle, {}}, false, b)));
    }
    // 4. Public formatBlynkEventLogLine rejects malformed WallClockUtcSynced with empty localIso!
    {
        auto badDirect = makeStampedSuccessEvent(4u, 4'000u);
        badDirect.timestamp.localIso[0] = '\0';
        char buf[kMaxBlynkStringPayloadLen + 1u]{};
        TEST_ASSERT_FALSE(formatBlynkEventLogLine(badDirect, buf));
    }
    // 5. observePipeline rejects invalid SystemState even when pipeline is empty!
    {
        VirtualClock clk;
        FakeBlynkTransport tr{&clk};
        CloudClient client(clk.port(), tr.port());
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                                static_cast<uint8_t>(client.begin(makeValidCloudConfig())));
        network_time_test::FakeWifiTransport wifi{&clk};
        network_time_test::FakeNtpTransport ntp{&clk};
        NetworkTimeService net(clk.port(), wifi.port(), ntp.port());
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                                static_cast<uint8_t>(net.begin(network_time_test::makeValidConfig())));
        event_log_test::FakeSerialSink sink;
        SortingOutcomePipeline emptyPipe(sink.port());
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::InvalidPayload),
                                static_cast<uint8_t>(client.observePipeline(emptyPipe, net, {static_cast<SystemState>(99u), {}})));
    }
}

inline void test_remediation_m02_m03_m05_strict_no_io_same_tick_cmd_guard_and_backoff_clear() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient client(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.begin(makeValidCloudConfig())));

    const auto onNet = makeOnlineNetwork(true);
    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};
    client.tick(onNet, live, true);
    tr.status = BlynkTransportStatus::Connected;
    clk.advanceMs(100u);
    client.tick(onNet, live, true);
    const uint32_t sess = client.status().activeSessionId;

    // M-03: Tick that receives a V4 command MUST NOT issue an outbound writePin on the same tick!
    const unsigned writesBeforeCmd = tr.writeCalls;
    tr.incomingCommands.push({BlynkPins::kAutoMode, 0, sess, 1u, false});
    clk.advanceMs(100u);
    const auto rCmd = client.tick(onNet, live, true);
    TEST_ASSERT_TRUE(rCmd.commandReceivedThisTick);
    TEST_ASSERT_EQUAL_UINT8(0u, rCmd.writesSubmittedThisTick);
    TEST_ASSERT_EQUAL_UINT(writesBeforeCmd, tr.writeCalls);

    // M-02: WiFi loss while allowNetworkIo == false MUST NOT call transport_.abortConnect until allowNetworkIo == true!
    const unsigned abortsBeforeNoIo = tr.abortCalls;
    clk.advanceMs(10u);
    client.tick(makeOfflineNetwork(), live, false);
    TEST_ASSERT_FALSE(client.status().blynkConnected);
    TEST_ASSERT_EQUAL_UINT(abortsBeforeNoIo, tr.abortCalls);
    // Next allowNetworkIo == true tick executes the deferred abort cleanly!
    clk.advanceMs(10u);
    client.tick(makeOfflineNetwork(), live, true);
    TEST_ASSERT_EQUAL_UINT(abortsBeforeNoIo + 1u, tr.abortCalls);

    // M-05: BackoffWait -> WaitingForWifi clears stale currentBackoffMs!
    tr.acceptBegin = false;
    clk.advanceMs(10u);
    client.tick(onNet, live, true);  // Enters BackoffWait (15,000 ms)
    TEST_ASSERT_EQUAL_UINT32(15'000u, client.status().currentBackoffMs);
    clk.advanceMs(10u);
    client.tick(makeOfflineNetwork(), live, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkConnectionState::WaitingForWifi),
                            static_cast<uint8_t>(client.status().blynkState));
    TEST_ASSERT_EQUAL_UINT32(0u, client.status().currentBackoffMs);

    // M-05: requestReconnect() wakes BackoffWait immediately without waiting full backoff!
    clk.advanceMs(10u);
    client.tick(onNet, live, true);  // Enters BackoffWait again
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkConnectionState::BackoffWait),
                            static_cast<uint8_t>(client.status().blynkState));
    client.requestReconnect();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkConnectionState::WaitingForWifi),
                            static_cast<uint8_t>(client.status().blynkState));
    TEST_ASSERT_EQUAL_UINT32(0u, client.status().currentBackoffMs);
}

inline void test_remediation_i02_stage15_handover_replay_and_duplicate_protection() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient client(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.begin(makeValidCloudConfig())));

    const auto onNet = makeOnlineNetwork(true);
    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};

    // Offline burst: accept #1 & extract for Stage 15, then accept #2 & extract for Stage 15.
    const auto ev1 = makeStampedSuccessEvent(1u, 1'000u, MaturityCategory::Mentah, SizeCategory::Kecil, false);
    const auto ev2 = makeStampedSuccessEvent(2u, 2'000u, MaturityCategory::Matang, SizeCategory::Besar, false);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.submitCycleEvent(ev1, {1u, 0u, 0u, 0u}, live)));
    const auto handed1 = client.takePendingEventForStage15Handover();
    TEST_ASSERT_TRUE(handed1.has_value());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.submitCycleEvent(ev2, {1u, 0u, 1u, 0u}, live)));
    const auto handed2 = client.takePendingEventForStage15Handover();
    TEST_ASSERT_TRUE(handed2.has_value());

    // Connect Blynk and drain initial status sync.
    client.tick(onNet, live, true);
    tr.status = BlynkTransportStatus::Connected;
    clk.advanceMs(100u);
    client.tick(onNet, live, true);
    for (unsigned i = 0; i < 10u && client.status().statusSyncPending; ++i) {
        clk.advanceMs(100u);
        client.tick(onNet, live, true);
    }

    // Replay ev1 (cycleId=1) via submitHandoverReplayEvent -> succeeds & submits!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.submitHandoverReplayEvent(*handed1)));
    // Busy slot rejects second replay while first is still draining.
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::PendingEventBusy),
                            static_cast<uint8_t>(client.submitHandoverReplayEvent(*handed2)));
    for (unsigned i = 0; i < 30u && client.hasPendingEvent(); ++i) {
        clk.advanceMs(100u);
        client.tick(onNet, live, true);
    }
    TEST_ASSERT_EQUAL_UINT32(1u, client.status().submittedEventCount);
    TEST_ASSERT_EQUAL_UINT32(1u, client.status().lastSubmittedCycleId);

    // Replaying already-submitted ev1 AGAIN MUST fail with DuplicateEvent!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::DuplicateEvent),
                            static_cast<uint8_t>(client.submitHandoverReplayEvent(*handed1)));

    // Replay ev2 (cycleId=2) -> succeeds & submits!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.submitHandoverReplayEvent(*handed2)));
    for (unsigned i = 0; i < 30u && client.hasPendingEvent(); ++i) {
        clk.advanceMs(100u);
        client.tick(onNet, live, true);
    }
    TEST_ASSERT_EQUAL_UINT32(2u, client.status().submittedEventCount);
    TEST_ASSERT_EQUAL_UINT32(2u, client.status().lastSubmittedCycleId);
}

inline void test_remediation_m01_m04_branch_coverage_aborts_rejected_holdover_and_cmd_wraparound() {
    // 1. Overlong templateId/templateName/authToken/host and > kHalfU32 policy rejected.
    const auto base = makeValidCloudConfig();
    { auto c = base; c.credentials.templateId = "123456789012345678901234567890123"; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.credentials.authToken = "12345678901234567890123456789012345678901234567890123456789012345"; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.server.host = "12345678901234567890123456789012345678901234567890123456789012345"; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }
    { auto c = base; c.policy.connectTimeoutMs = 0x80000000u; TEST_ASSERT_FALSE(validateCloudClientConfig(c)); }

    // 2. CycleDisposition::Rejected ("REJ:"), WallClockHoldover, and M-04 consistent V10/V11 route & CMD S1:OPENED!
    {
        CycleOutcome rej{};
        rej.cycleId = 7u;
        rej.uptimeMs = 7'000u;
        rej.disposition = CycleDisposition::Rejected;
        rej.reason = CycleReason::Classification;
        SortingEventRecord ev{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(rej, ev)));
        StampedEventRecord st{};
        st.stage11Event = ev;
        st.stampedRecord = ev.record;
        st.timestamp.source = TimestampSource::WallClockHoldover;
        st.timestamp.eventUptimeMs = 7'000u;
        st.timestamp.utcEpochSec = 1797163200LL;
        TEST_ASSERT_TRUE(formatUtcIso8601(1797163200LL, st.timestamp.utcIso8601));
        TEST_ASSERT_TRUE(formatLocalIso(1797163200LL, TimezoneConfig{7 * 3600, 0}, st.timestamp.localIso));

        BlynkWriteBatch b{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                                static_cast<uint8_t>(buildEventTelemetryBatch(st, {}, {SystemState::Idle, {}}, false, b)));
        const auto* wLog = findPinInBatch(b, BlynkPins::kEventLog);
        TEST_ASSERT_NOT_NULL(wLog);
        TEST_ASSERT_NOT_NULL(std::strstr(wLog->stringValue, "REJ:CLS"));
        TEST_ASSERT_NOT_NULL(std::strstr(wLog->stringValue, "2026-12-13 19:00:00"));
    }
    {
        // M-04: completed release uses past-tense "CMD S1:OPENED" and consistent ->W3 suffix.
        auto ok = makeStampedSuccessEvent(8u, 8'000u, MaturityCategory::Matang, SizeCategory::Besar, true);
        char srv[kMaxBlynkStringPayloadLen + 1u]{};
        TEST_ASSERT_TRUE(formatBlynkServoStatus(ok.stage11Event, srv));
        TEST_ASSERT_NOT_NULL(std::strstr(srv, "CMD S1:OPENED"));
        TEST_ASSERT_NOT_NULL(std::strstr(srv, "->W3"));
    }

    // 3. Connected updateLiveStatus triggers statusSyncPending & rejects invalid payload;
    //    pollCmdCostUs > 4000 us triggers second midElapsedUs guard inside stepOutboundWrites;
    //    commandSeq == 0 rejected & forward wraparound 0xFFFFFFFE -> 1 accepted;
    //    re-entrant begin() while Connected calls abortConnect!
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient client(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok), static_cast<uint8_t>(client.begin(base)));
    const auto onNet = makeOnlineNetwork(true);
    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};

    client.tick(onNet, live, true);
    tr.status = BlynkTransportStatus::Connected;
    clk.advanceMs(100u);
    client.tick(onNet, live, true);
    for (unsigned i = 0; i < 10u && client.status().statusSyncPending; ++i) {
        clk.advanceMs(100u);
        client.tick(onNet, live, true);
    }
    TEST_ASSERT_FALSE(client.status().statusSyncPending);

    // Invalid state in updateLiveStatus rejected; valid state while connected triggers statusSyncPending!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::InvalidPayload),
                            static_cast<uint8_t>(client.updateLiveStatus({}, {static_cast<SystemState>(99u), {}})));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(client.updateLiveStatus({1u, 1u, 1u, 0u}, live)));
    TEST_ASSERT_TRUE(client.status().statusSyncPending);

    // Second midElapsedUs guard inside stepOutboundWrites triggered via pollCmdCostUs = 4050!
    const unsigned writesBeforePollOv = tr.writeCalls;
    tr.pollCmdCostUs = 4'050u;
    clk.advanceMs(200u);
    const auto rMid2 = client.tick(onNet, live, true);
    TEST_ASSERT_TRUE(rMid2.timingOverrun);
    TEST_ASSERT_EQUAL_UINT(writesBeforePollOv, tr.writeCalls);
    tr.pollCmdCostUs = 15u;

    // commandSeq == 0 rejected; forward wraparound 0xFFFFFFFE -> 1 accepted!
    const uint32_t sess = client.status().activeSessionId;
    tr.incomingCommands.push({BlynkPins::kAutoMode, 0, sess, 0u, false});
    clk.advanceMs(100u);
    TEST_ASSERT_FALSE(client.tick(onNet, live, true).commandAcceptedThisTick);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkCommandRejectReason::StaleCommand),
                            static_cast<uint8_t>(client.lastCommandRejectReason()));

    tr.incomingCommands.push({BlynkPins::kAutoMode, 0, sess, 0xFFFFFFFEu, false});
    clk.advanceMs(100u);
    TEST_ASSERT_TRUE(client.tick(onNet, live, true).commandAcceptedThisTick);
    tr.incomingCommands.push({BlynkPins::kAutoMode, 1, sess, 1u, false});
    clk.advanceMs(100u);
    TEST_ASSERT_TRUE(client.tick(onNet, live, true).commandAcceptedThisTick);

    // Re-entrant begin() while Connected MUST call abortConnect cleanly!
    const unsigned abortsBeforeRebegin = tr.abortCalls;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok), static_cast<uint8_t>(client.begin(base)));
    TEST_ASSERT_EQUAL_UINT(abortsBeforeRebegin + 1u, tr.abortCalls);
}

}  // namespace cloud_client_test
