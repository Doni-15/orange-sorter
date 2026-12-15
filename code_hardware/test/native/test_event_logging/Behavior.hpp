#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <unity.h>

#include "Oracle.hpp"

namespace event_log_test {

inline void test_csv_header_exact_and_boundaries() {
    char buf[512];
    std::memset(buf, 'X', sizeof(buf));
    std::size_t len = 999;

    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(formatCsvHeader(buf, sizeof(buf), len)));
    const std::string expected = std::string(kEventCsvHeader) + "\n";
    TEST_ASSERT_EQUAL_UINT(expected.size(), len);
    TEST_ASSERT_EQUAL_STRING(expected.c_str(), buf);

    const auto parsed = parseSingleCsvRow(buf, len);
    TEST_ASSERT_TRUE(parsed.ok);
    TEST_ASSERT_EQUAL_UINT(kEventCsvColumnCount, parsed.fields.size());
    TEST_ASSERT_EQUAL_STRING("cycle_id", parsed.fields[0].c_str());
    TEST_ASSERT_EQUAL_STRING("diameter_cm", parsed.fields[12].c_str());
    TEST_ASSERT_EQUAL_STRING("servo_s2_cmd_deg", parsed.fields[17].c_str());
    TEST_ASSERT_EQUAL_STRING("chamber_exit", parsed.fields[20].c_str());
    TEST_ASSERT_EQUAL_STRING("model_version", parsed.fields[23].c_str());

    // Exact boundary: len + 1 succeeds, len fails with BufferTooSmall and clears buffer.
    std::memset(buf, 'Z', sizeof(buf));
    std::size_t exactLen = 0;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(formatCsvHeader(buf, expected.size() + 1u, exactLen)));
    TEST_ASSERT_EQUAL_UINT(expected.size(), exactLen);

    std::strcpy(buf, "STALE_HEADER_DATA");
    std::size_t failLen = 77;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::BufferTooSmall),
                            static_cast<uint8_t>(formatCsvHeader(buf, expected.size(), failLen)));
    TEST_ASSERT_EQUAL_UINT(0u, failLen);
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);

    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::BufferTooSmall),
                            static_cast<uint8_t>(formatCsvHeader(nullptr, 512u, failLen)));
    TEST_ASSERT_EQUAL_UINT(0u, failLen);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::BufferTooSmall),
                            static_cast<uint8_t>(formatCsvHeader(buf, 0u, failLen)));
    TEST_ASSERT_EQUAL_UINT(0u, failLen);
}

inline void test_all_nine_valid_combinations_against_golden_oracle_and_csv_roundtrip() {
    struct Combo {
        MaturityCategory mat;
        const char* matStr;
        SizeCategory size;
        const char* sizeStr;
        float diamMm;
        const char* gradeStr;
        const char* binStr;
        float cmdDeg;
    };
    const Combo combos[9] = {
        {MaturityCategory::Mentah, "MENTAH", SizeCategory::Kecil, "KECIL", 54.0f, "NOT_APPLICABLE", "W1_MENTAH", -35.0f},
        {MaturityCategory::Mentah, "MENTAH", SizeCategory::Sedang, "SEDANG", 70.0f, "NOT_APPLICABLE", "W1_MENTAH", -35.0f},
        {MaturityCategory::Mentah, "MENTAH", SizeCategory::Besar, "BESAR", 86.5f, "NOT_APPLICABLE", "W1_MENTAH", -35.0f},
        {MaturityCategory::SetengahMatang, "SETENGAH_MATANG", SizeCategory::Kecil, "KECIL", 55.2f, "NOT_APPLICABLE", "W2_SETENGAH_MATANG", 0.0f},
        {MaturityCategory::SetengahMatang, "SETENGAH_MATANG", SizeCategory::Sedang, "SEDANG", 71.4f, "NOT_APPLICABLE", "W2_SETENGAH_MATANG", 0.0f},
        {MaturityCategory::SetengahMatang, "SETENGAH_MATANG", SizeCategory::Besar, "BESAR", 88.0f, "NOT_APPLICABLE", "W2_SETENGAH_MATANG", 0.0f},
        {MaturityCategory::Matang, "MATANG", SizeCategory::Kecil, "KECIL", 52.5f, "EKONOMIS", "W3_MATANG", 35.0f},
        {MaturityCategory::Matang, "MATANG", SizeCategory::Sedang, "SEDANG", 72.0f, "STANDAR", "W3_MATANG", 35.0f},
        {MaturityCategory::Matang, "MATANG", SizeCategory::Besar, "BESAR", 91.25f, "PREMIUM", "W3_MATANG", 35.0f},
    };

    for (uint32_t i = 0; i < 9u; ++i) {
        const auto& c = combos[i];
        const auto outcome = makeValidSuccessOutcome(
            i + 1u, 100u + i, 5'000u + i * 1'000u, c.mat, c.size, 102.8f, c.diamMm, "RULE_BASELINE_v1");

        SortingEventRecord event{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(outcome, event)));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(validateEventRecord(event)));

        // Mandatory SortingRecord snapshot honesty checks.
        TEST_ASSERT_EQUAL_UINT32(i + 1u, event.record.sequenceId);
        TEST_ASSERT_EQUAL_UINT32(5'000u + i * 1'000u, event.record.uptimeMs);
        TEST_ASSERT_EQUAL_CHAR('\0', event.record.timestampIso[0]);  // Never fabricate NTP before Stage 13
        TEST_ASSERT_FALSE(event.record.syncedToCloud);
        TEST_ASSERT_TRUE(event.record.gateReleased);
        TEST_ASSERT_FLOAT_WITHIN(0.01f, c.cmdDeg, event.record.servoS2AngleDeg);
        TEST_ASSERT_EQUAL_INT8(static_cast<int8_t>(c.mat), static_cast<int8_t>(event.record.classification.maturity));
        TEST_ASSERT_EQUAL_INT8(static_cast<int8_t>(c.size), static_cast<int8_t>(event.record.classification.size));
        TEST_ASSERT_EQUAL_INT8(static_cast<int8_t>(outcome.route->targetBin),
                               static_cast<int8_t>(event.record.classification.targetBin));
        TEST_ASSERT_EQUAL_INT8(static_cast<int8_t>(outcome.route->businessGrade),
                               static_cast<int8_t>(event.record.classification.businessGrade));

        // Independent golden-record CSV oracle comparison.
        char csv[kEventMaxPayloadBytes];
        std::size_t csvLen = 0;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(formatCsvRow(event, csv, sizeof(csv), csvLen)));
        const std::string expected = buildExpectedGoldenCsvRow(
            outcome.cycleId, outcome.attemptId, outcome.uptimeMs,
            "SUCCESS", "NONE", outcome.measurement->color, outcome.measurement->size,
            c.sizeStr, c.matStr, c.gradeStr, c.binStr, c.cmdDeg,
            true, true, true, 42u, "SYNTHETIC", "RULE_BASELINE_v1");
        TEST_ASSERT_EQUAL_UINT(expected.size(), csvLen);
        TEST_ASSERT_EQUAL_STRING(expected.c_str(), csv);

        // Independent RFC-4180 round-trip parse verification.
        const auto parsed = parseSingleCsvRow(csv, csvLen);
        TEST_ASSERT_TRUE(parsed.ok);
        TEST_ASSERT_EQUAL_UINT(kEventCsvColumnCount, parsed.fields.size());
        TEST_ASSERT_EQUAL_STRING(std::to_string(i + 1u).c_str(), parsed.fields[0].c_str());
        TEST_ASSERT_EQUAL_STRING("UPTIME_MS", parsed.fields[3].c_str());
        TEST_ASSERT_EQUAL_STRING("SUCCESS", parsed.fields[4].c_str());
        TEST_ASSERT_EQUAL_STRING("NONE", parsed.fields[5].c_str());
        TEST_ASSERT_EQUAL_STRING(c.sizeStr, parsed.fields[13].c_str());
        TEST_ASSERT_EQUAL_STRING(c.matStr, parsed.fields[14].c_str());
        TEST_ASSERT_EQUAL_STRING(c.gradeStr, parsed.fields[15].c_str());
        TEST_ASSERT_EQUAL_STRING(c.binStr, parsed.fields[16].c_str());
        TEST_ASSERT_EQUAL_STRING("1", parsed.fields[18].c_str());
        TEST_ASSERT_EQUAL_STRING("1", parsed.fields[19].c_str());
        TEST_ASSERT_EQUAL_STRING("1", parsed.fields[20].c_str());
        TEST_ASSERT_EQUAL_STRING("RULE_BASELINE_v1", parsed.fields[23].c_str());

        // Independent golden-record EventLine oracle comparison (exact full-line match + determinism).
        char line1[kEventMaxPayloadBytes];
        char line2[kEventMaxPayloadBytes];
        std::size_t lineLen1 = 0;
        std::size_t lineLen2 = 0;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(formatEventLine(event, line1, sizeof(line1), lineLen1)));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(formatEventLine(event, line2, sizeof(line2), lineLen2)));
        const std::string expectedLine = buildExpectedGoldenEventLine(
            outcome.cycleId, outcome.attemptId, outcome.uptimeMs,
            "SUCCESS", "NONE", outcome.measurement->color, outcome.measurement->size,
            c.sizeStr, c.matStr, c.gradeStr, c.binStr, c.cmdDeg,
            true, true, true, 42u, "SYNTHETIC", "RULE_BASELINE_v1");
        TEST_ASSERT_EQUAL_UINT(expectedLine.size(), lineLen1);
        TEST_ASSERT_EQUAL_STRING(expectedLine.c_str(), line1);
        TEST_ASSERT_EQUAL_UINT(lineLen1, lineLen2);
        TEST_ASSERT_EQUAL_STRING(line1, line2);
    }
}

inline void test_rejected_and_fault_outcomes_preserve_honest_missing_semantics() {
    // 1. Early Rejected (no measurement, no labels, no route, no guide angle).
    CycleOutcome rej{};
    rej.cycleId = 7u;
    rej.uptimeMs = 1'234u;
    rej.disposition = CycleDisposition::Rejected;
    rej.reason = CycleReason::Presence;

    SortingEventRecord event{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(mapOutcomeToEventRecord(rej, event)));
    TEST_ASSERT_FALSE(event.hasMeasurement);
    TEST_ASSERT_FALSE(event.hasClassification);
    TEST_ASSERT_FALSE(event.hasRoute);
    TEST_ASSERT_FALSE(event.hasGuideCommandDeg);
    TEST_ASSERT_TRUE(std::isnan(event.record.servoS2AngleDeg));  // Must NOT fake 0.0 deg (W2)
    TEST_ASSERT_FALSE(event.record.gateReleased);
    TEST_ASSERT_EQUAL_CHAR('\0', event.record.timestampIso[0]);

    char csv[kEventMaxPayloadBytes];
    std::size_t len = 0;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(formatCsvRow(event, csv, sizeof(csv), len)));
    const std::string expectedRej = buildExpectedGoldenCsvRow(
        7u, std::nullopt, 1'234u, "REJECTED", "PRESENCE",
        std::nullopt, std::nullopt, "", "", "", "", std::nullopt,
        false, false, false, std::nullopt, "", "");
    TEST_ASSERT_EQUAL_STRING(expectedRej.c_str(), csv);
    const auto parsedRej = parseSingleCsvRow(csv, len);
    TEST_ASSERT_TRUE(parsedRej.ok);
    TEST_ASSERT_EQUAL_UINT(kEventCsvColumnCount, parsedRej.fields.size());
    TEST_ASSERT_EQUAL_STRING("", parsedRej.fields[6].c_str());   // r empty, NOT 0
    TEST_ASSERT_EQUAL_STRING("", parsedRej.fields[11].c_str());  // diameter_mm empty, NOT 0.00
    TEST_ASSERT_EQUAL_STRING("", parsedRej.fields[17].c_str());  // servo_s2_cmd_deg empty, NOT 0.0

    char line[kEventMaxPayloadBytes];
    std::size_t lineLen = 0;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(formatEventLine(event, line, sizeof(line), lineLen)));
    const std::string expectedRejLine = buildExpectedGoldenEventLine(
        7u, std::nullopt, 1'234u, "REJECTED", "PRESENCE",
        std::nullopt, std::nullopt, "", "", "", "", std::nullopt,
        false, false, false, std::nullopt, "", "");
    TEST_ASSERT_EQUAL_UINT(expectedRejLine.size(), lineLen);
    TEST_ASSERT_EQUAL_STRING(expectedRejLine.c_str(), line);

    // 2. Rejected on Unknown classification (matches OrangeSorter::classify behavior).
    CycleOutcome unk = makeValidSuccessOutcome(8u, 11u, 6'000u);
    unk.disposition = CycleDisposition::Rejected;
    unk.reason = CycleReason::Classification;
    unk.labels->maturity = MaturityCategory::Unknown;
    unk.route = classification::mapSortingDecision(*unk.labels, unk.measurement->provenance);
    unk.guideCommandDeg.reset();
    unk.openAccepted = false;
    unk.commandedOpen = false;
    unk.chamberExit = false;

    SortingEventRecord unkEvent{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(mapOutcomeToEventRecord(unk, unkEvent)));
    TEST_ASSERT_TRUE(unkEvent.hasClassification);
    TEST_ASSERT_TRUE(unkEvent.hasRoute);
    TEST_ASSERT_FALSE(unkEvent.hasGuideCommandDeg);
    TEST_ASSERT_TRUE(std::isnan(unkEvent.record.servoS2AngleDeg));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(formatCsvRow(unkEvent, csv, sizeof(csv), len)));
    const auto parsedUnk = parseSingleCsvRow(csv, len);
    TEST_ASSERT_TRUE(parsedUnk.ok);
    TEST_ASSERT_EQUAL_STRING("REJECTED", parsedUnk.fields[4].c_str());
    TEST_ASSERT_EQUAL_STRING("UNKNOWN", parsedUnk.fields[14].c_str());
    TEST_ASSERT_EQUAL_STRING("UNKNOWN", parsedUnk.fields[15].c_str());
    TEST_ASSERT_EQUAL_STRING("NONE", parsedUnk.fields[16].c_str());
    TEST_ASSERT_EQUAL_STRING("", parsedUnk.fields[17].c_str());

    // 3. Mid-slew Fault during PositioningGuide (commanded angle 12.5 deg != 35.0 deg, gate closed).
    CycleOutcome midSlew = makeValidSuccessOutcome(9u, 12u, 7'000u);
    midSlew.disposition = CycleDisposition::Fault;
    midSlew.reason = CycleReason::Stop;
    midSlew.guideCommandDeg = 12.5f;
    midSlew.openAccepted = false;
    midSlew.commandedOpen = false;
    midSlew.chamberExit = false;

    SortingEventRecord slewEvent{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(mapOutcomeToEventRecord(midSlew, slewEvent)));
    TEST_ASSERT_TRUE(slewEvent.hasGuideCommandDeg);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 12.5f, slewEvent.record.servoS2AngleDeg);
    TEST_ASSERT_FALSE(slewEvent.record.gateReleased);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(formatCsvRow(slewEvent, csv, sizeof(csv), len)));
    const auto parsedSlew = parseSingleCsvRow(csv, len);
    TEST_ASSERT_TRUE(parsedSlew.ok);
    TEST_ASSERT_EQUAL_STRING("FAULT", parsedSlew.fields[4].c_str());
    TEST_ASSERT_EQUAL_STRING("STOP", parsedSlew.fields[5].c_str());
    TEST_ASSERT_EQUAL_STRING("12.5", parsedSlew.fields[17].c_str());
    TEST_ASSERT_EQUAL_STRING("0", parsedSlew.fields[20].c_str());

    // 4. Fault during WaitingSettle: gate opened, chamberExit false -> gateReleased must be false.
    CycleOutcome releaseFault = makeValidSuccessOutcome(10u, 13u, 8'000u);
    releaseFault.disposition = CycleDisposition::Fault;
    releaseFault.reason = CycleReason::Timeout;
    releaseFault.chamberExit = false;

    SortingEventRecord relEvent{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(mapOutcomeToEventRecord(releaseFault, relEvent)));
    TEST_ASSERT_TRUE(relEvent.openAccepted);
    TEST_ASSERT_TRUE(relEvent.commandedOpen);
    TEST_ASSERT_FALSE(relEvent.chamberExit);
    TEST_ASSERT_FALSE(relEvent.record.gateReleased);

    // 5. Fault after chamberExit (e.g., ClosingGate timeout): remains FAULT, never promoted to SUCCESS.
    CycleOutcome closeFault = makeValidSuccessOutcome(11u, 14u, 9'000u);
    closeFault.disposition = CycleDisposition::Fault;
    closeFault.reason = CycleReason::Interlock;

    SortingEventRecord closeEvent{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(mapOutcomeToEventRecord(closeFault, closeEvent)));
    TEST_ASSERT_TRUE(closeEvent.disposition == CycleDisposition::Fault);
    TEST_ASSERT_TRUE(closeEvent.record.gateReleased);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(formatCsvRow(closeEvent, csv, sizeof(csv), len)));
    const auto parsedClose = parseSingleCsvRow(csv, len);
    TEST_ASSERT_TRUE(parsedClose.ok);
    TEST_ASSERT_EQUAL_STRING("FAULT", parsedClose.fields[4].c_str());
    TEST_ASSERT_EQUAL_STRING("INTERLOCK", parsedClose.fields[5].c_str());

    // 6. Fault during ReleasingFruit: openAccepted=true, commandedOpen=false, chamberExit=true.
    // Real OrangeSorter path when PresenceEventKind::Exit fires before GateState::Open.
    CycleOutcome earlyExitFault = makeValidSuccessOutcome(12u, 15u, 9'500u);
    earlyExitFault.disposition = CycleDisposition::Fault;
    earlyExitFault.reason = CycleReason::Actuator;
    earlyExitFault.openAccepted = true;
    earlyExitFault.commandedOpen = false;
    earlyExitFault.chamberExit = true;

    SortingEventRecord earlyExitEvent{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(mapOutcomeToEventRecord(earlyExitFault, earlyExitEvent)));
    TEST_ASSERT_TRUE(earlyExitEvent.openAccepted);
    TEST_ASSERT_FALSE(earlyExitEvent.commandedOpen);
    TEST_ASSERT_TRUE(earlyExitEvent.chamberExit);
    TEST_ASSERT_FALSE(earlyExitEvent.record.gateReleased);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(formatEventLine(earlyExitEvent, line, sizeof(line), lineLen)));
    const std::string expectedEarlyExitLine = buildExpectedGoldenEventLine(
        12u, 15u, 9'500u, "FAULT", "ACTUATOR",
        earlyExitFault.measurement->color, earlyExitFault.measurement->size,
        "SEDANG", "MATANG", "STANDAR", "W3_MATANG", 35.0f,
        true, false, true, 42u, "SYNTHETIC", "RULE_BASELINE_v1");
    TEST_ASSERT_EQUAL_STRING(expectedEarlyExitLine.c_str(), line);

    // 7. Fault mid-Measuring: attemptId populated, measurement absent.
    CycleOutcome midMeasFault{};
    midMeasFault.cycleId = 13u;
    midMeasFault.attemptId = 77u;
    midMeasFault.uptimeMs = 10'100u;
    midMeasFault.disposition = CycleDisposition::Fault;
    midMeasFault.reason = CycleReason::Sensor;

    SortingEventRecord midMeasEvent{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(mapOutcomeToEventRecord(midMeasFault, midMeasEvent)));
    TEST_ASSERT_TRUE(midMeasEvent.attemptId.has_value() && *midMeasEvent.attemptId == 77u);
    TEST_ASSERT_FALSE(midMeasEvent.hasMeasurement);
    TEST_ASSERT_TRUE(std::isnan(midMeasEvent.record.servoS2AngleDeg));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(formatCsvRow(midMeasEvent, csv, sizeof(csv), len)));
    const std::string expectedMidMeasCsv = buildExpectedGoldenCsvRow(
        13u, 77u, 10'100u, "FAULT", "SENSOR",
        std::nullopt, std::nullopt, "", "", "", "", std::nullopt,
        false, false, false, std::nullopt, "", "");
    TEST_ASSERT_EQUAL_STRING(expectedMidMeasCsv.c_str(), csv);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(formatEventLine(midMeasEvent, line, sizeof(line), lineLen)));
    const std::string expectedMidMeasLine = buildExpectedGoldenEventLine(
        13u, 77u, 10'100u, "FAULT", "SENSOR",
        std::nullopt, std::nullopt, "", "", "", "", std::nullopt,
        false, false, false, std::nullopt, "", "");
    TEST_ASSERT_EQUAL_STRING(expectedMidMeasLine.c_str(), line);
}

inline void test_rejects_missing_partial_invalid_enums_and_corrupted_metadata() {
    // Sanity: baseline valid outcome must pass so an always-reject implementation cannot satisfy this test.
    {
        SortingEventRecord sanity{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(makeValidSuccessOutcome(), sanity)));
    }
    auto expectInvalid = [](const CycleOutcome& bad) {
        SortingEventRecord out{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::InvalidOutcome),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(bad, out)));
    };

    // Missing cycleId.
    {
        auto o = makeValidSuccessOutcome();
        o.cycleId = 0u;
        expectInvalid(o);
    }
    // Success with non-None reason.
    {
        auto o = makeValidSuccessOutcome();
        o.reason = CycleReason::Timeout;
        expectInvalid(o);
    }
    // Fault / Rejected with CycleReason::None.
    {
        auto o = makeValidSuccessOutcome();
        o.disposition = CycleDisposition::Fault;
        o.reason = CycleReason::None;
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.disposition = CycleDisposition::Rejected;
        o.reason = CycleReason::None;
        expectInvalid(o);
    }
    // Missing measurement on Success.
    {
        auto o = makeValidSuccessOutcome();
        o.measurement.reset();
        expectInvalid(o);
    }
    // Partial measurement flags on Success and Fault.
    {
        auto o = makeValidSuccessOutcome();
        o.measurement->complete = false;
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.disposition = CycleDisposition::Fault;
        o.reason = CycleReason::Sensor;
        o.measurement->color.valid = false;
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.disposition = CycleDisposition::Fault;
        o.reason = CycleReason::Sensor;
        o.measurement->size.valid = false;
        expectInvalid(o);
    }
    // Missing or zero or mismatched attemptId.
    {
        auto o = makeValidSuccessOutcome();
        o.attemptId.reset();
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.attemptId = 0u;
        o.measurement->sequenceId = 0u;
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.measurement->sequenceId = *o.attemptId + 1u;
        expectInvalid(o);
    }
    // Invalid provenance.
    {
        auto o = makeValidSuccessOutcome();
        o.measurement->provenance.profileId = 0u;
        o.route->provenance.profileId = 0u;
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.measurement->provenance.origin = CalibrationOrigin::Unspecified;
        o.route->provenance.origin = CalibrationOrigin::Unspecified;
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.route->provenance.profileId = 999u;  // Mismatch against measurement
        expectInvalid(o);
    }
    // Invalid enums across all enum types.
    {
        auto o = makeValidSuccessOutcome();
        o.disposition = static_cast<CycleDisposition>(99);
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.disposition = CycleDisposition::Fault;
        o.reason = static_cast<CycleReason>(99);
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.labels->maturity = static_cast<MaturityCategory>(42);
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.labels->size = static_cast<SizeCategory>(42);
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.route->targetBin = static_cast<TargetBin>(42);
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.route->businessGrade = static_cast<BusinessGrade>(42);
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.measurement->provenance.origin = static_cast<CalibrationOrigin>(99);
        o.route->provenance.origin = static_cast<CalibrationOrigin>(99);
        expectInvalid(o);
    }
    // Missing or invalid modelVersion / control characters / overlong.
    {
        auto o = makeValidSuccessOutcome();
        o.labels->modelVersion = nullptr;
        o.route->modelVersion = nullptr;
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.labels->modelVersion = "";
        o.route->modelVersion = "";
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.labels->modelVersion = "UNINITIALIZED";
        o.route->modelVersion = "UNINITIALIZED";
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.labels->modelVersion = "bad\nline";
        o.route->modelVersion = "bad\nline";
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.labels->modelVersion = "bad\rline";
        o.route->modelVersion = "bad\rline";
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.route->modelVersion = "DIFFERENT_VER";
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        static const char kTooLong[70] = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
        o.labels->modelVersion = kTooLong;
        o.route->modelVersion = kTooLong;
        expectInvalid(o);
    }
    // Smuggled targetBin/businessGrade in labels, or route contradicting Stage 9 business rules.
    {
        auto o = makeValidSuccessOutcome();
        o.labels->targetBin = TargetBin::W1_Mentah;
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.route->targetBin = TargetBin::W1_Mentah;  // Contradicts Matang -> W3
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.route->businessGrade = BusinessGrade::Premium;  // Contradicts Matang+Sedang -> Standar
        expectInvalid(o);
    }
    // Orphaned downstream fields.
    {
        auto o = makeValidSuccessOutcome();
        o.disposition = CycleDisposition::Fault;
        o.reason = CycleReason::Actuator;
        o.labels.reset();  // route present without labels
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.disposition = CycleDisposition::Fault;
        o.reason = CycleReason::Actuator;
        o.route.reset();  // guideCommandDeg present without route
        expectInvalid(o);
    }
    // Guide command mismatch on Success or out-of-envelope on Fault.
    {
        auto o = makeValidSuccessOutcome();
        o.guideCommandDeg = 0.0f;  // W3 requires +35.0 deg
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.disposition = CycleDisposition::Fault;
        o.reason = CycleReason::Actuator;
        o.guideCommandDeg = 45.0f;  // Outside [-38, +38] mechanical guard
        expectInvalid(o);
    }
    // Gate release invariants.
    {
        auto o = makeValidSuccessOutcome();
        o.chamberExit = false;  // Success requires chamberExit
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.commandedOpen = false;
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.disposition = CycleDisposition::Fault;
        o.reason = CycleReason::Actuator;
        o.openAccepted = false;
        o.commandedOpen = true;  // Cannot command open without openAccepted
        expectInvalid(o);
    }
    {
        auto o = makeValidSuccessOutcome();
        o.disposition = CycleDisposition::Fault;
        o.reason = CycleReason::Presence;
        o.openAccepted = false;
        o.commandedOpen = false;
        o.chamberExit = true;  // Cannot confirm exit without openAccepted
        expectInvalid(o);
    }
}

inline void test_validate_rejects_stale_and_tampered_records_and_clears_reused_buffer() {
    SortingEventRecord base{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(mapOutcomeToEventRecord(makeValidSuccessOutcome(), base)));

    auto expectInvalidRecord = [](const SortingEventRecord& tampered) {
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::InvalidRecord),
                                static_cast<uint8_t>(validateEventRecord(tampered)));
        char reused[kEventMaxPayloadBytes];
        std::strcpy(reused, "STALE_DIRTY_BUFFER_CONTENT");
        std::size_t outLen = 123u;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::InvalidRecord),
                                static_cast<uint8_t>(formatCsvRow(tampered, reused, sizeof(reused), outLen)));
        TEST_ASSERT_EQUAL_UINT(0u, outLen);
        TEST_ASSERT_EQUAL_CHAR('\0', reused[0]);

        std::strcpy(reused, "STALE_DIRTY_LINE_CONTENT");
        outLen = 456u;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::InvalidRecord),
                                static_cast<uint8_t>(formatEventLine(tampered, reused, sizeof(reused), outLen)));
        TEST_ASSERT_EQUAL_UINT(0u, outLen);
        TEST_ASSERT_EQUAL_CHAR('\0', reused[0]);
    };

    // Fabricated NTP timestamp before Stage 13.
    {
        auto r = base;
        std::strcpy(r.record.timestampIso, "2026-12-13 10:00:00");
        expectInvalidRecord(r);
    }
    // Fabricated cloud sync flag.
    {
        auto r = base;
        r.record.syncedToCloud = true;
        expectInvalidRecord(r);
    }
    // Fabricated gateReleased without chamberExit.
    {
        auto r = base;
        r.disposition = CycleDisposition::Fault;
        r.reason = CycleReason::Timeout;
        r.chamberExit = false;
        r.record.gateReleased = true;
        expectInvalidRecord(r);
    }
    // Stale/future sensor timestamps relative to cycle uptimeMs.
    {
        auto r = base;
        r.record.measurement.color.capturedAtMs = r.record.uptimeMs + 1u;
        expectInvalidRecord(r);
    }
    {
        auto r = base;
        r.record.measurement.size.capturedAtMs = r.record.uptimeMs + 1u;
        expectInvalidRecord(r);
    }
    {
        auto r = base;
        r.record.measurement.size.capturedAtMs = r.record.measurement.color.capturedAtMs - 1u;
        expectInvalidRecord(r);
    }
    // Modular half-range exceeded on total color->uptime span while individual hops stay <= INT32_MAX.
    {
        auto r = base;
        r.record.measurement.color.capturedAtMs = 0u;
        r.record.measurement.size.capturedAtMs = 0x50000000u;
        r.record.uptimeMs = 0x90000000u;
        expectInvalidRecord(r);
    }
    // Inconsistent absent guide angle (0.0f instead of NaN when !hasGuideCommandDeg).
    {
        SortingEventRecord r{};
        CycleOutcome rej{};
        rej.cycleId = 2u;
        rej.uptimeMs = 500u;
        rej.disposition = CycleDisposition::Rejected;
        rej.reason = CycleReason::Presence;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(rej, r)));
        r.record.servoS2AngleDeg = 0.0f;
        expectInvalidRecord(r);
    }
    // Stale classification maturity/size when hasClassification == false.
    {
        SortingEventRecord r{};
        CycleOutcome rej{};
        rej.cycleId = 2u;
        rej.uptimeMs = 500u;
        rej.disposition = CycleDisposition::Rejected;
        rej.reason = CycleReason::Presence;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(rej, r)));
        auto rMat = r;
        rMat.record.classification.maturity = MaturityCategory::Matang;
        expectInvalidRecord(rMat);

        auto rSize = r;
        rSize.record.classification.size = SizeCategory::Besar;
        expectInvalidRecord(rSize);
    }
    // Inconsistent diagnostic flags & direct null/zero buffer guard.
    {
        auto r = base;
        r.hasColor = false;
        expectInvalidRecord(r);
    }
    {
        auto r = base;
        r.hasSize = false;
        expectInvalidRecord(r);
    }
    {
        auto r = base;
        r.record.sequenceId = 0u;
        expectInvalidRecord(r);
    }
    {
        auto r = base;
        r.record.classification.targetBin = TargetBin::W1_Mentah;
        expectInvalidRecord(r);
    }
    {
        std::size_t outLen = 99u;
        char dummy[4] = "ABC";
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::BufferTooSmall),
                                static_cast<uint8_t>(formatCsvRow(base, nullptr, 128u, outLen)));
        TEST_ASSERT_EQUAL_UINT(0u, outLen);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::BufferTooSmall),
                                static_cast<uint8_t>(formatCsvRow(base, dummy, 0u, outLen)));
        TEST_ASSERT_EQUAL_UINT(0u, outLen);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::BufferTooSmall),
                                static_cast<uint8_t>(formatEventLine(base, nullptr, 128u, outLen)));
        TEST_ASSERT_EQUAL_UINT(0u, outLen);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::BufferTooSmall),
                                static_cast<uint8_t>(formatEventLine(base, dummy, 0u, outLen)));
        TEST_ASSERT_EQUAL_UINT(0u, outLen);
    }
}

inline void test_all_cycle_reasons_and_calibration_origins_format_deterministically() {
    struct ReasonCase { CycleReason reason; const char* text; };
    const ReasonCase reasons[9] = {
        {CycleReason::StartupOccupied, "STARTUP_OCCUPIED"},
        {CycleReason::Stop, "STOP"},
        {CycleReason::Timing, "TIMING"},
        {CycleReason::Timeout, "TIMEOUT"},
        {CycleReason::Presence, "PRESENCE"},
        {CycleReason::Sensor, "SENSOR"},
        {CycleReason::Classification, "CLASSIFICATION"},
        {CycleReason::Interlock, "INTERLOCK"},
        {CycleReason::Actuator, "ACTUATOR"},
    };
    for (uint32_t i = 0; i < 9u; ++i) {
        CycleOutcome o{};
        o.cycleId = i + 1u;
        o.uptimeMs = 1'000u + i;
        o.disposition = CycleDisposition::Fault;
        o.reason = reasons[i].reason;
        SortingEventRecord ev{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(o, ev)));
        char csv[kEventMaxPayloadBytes];
        std::size_t len = 0;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(formatCsvRow(ev, csv, sizeof(csv), len)));
        const auto p = parseSingleCsvRow(csv, len);
        TEST_ASSERT_TRUE(p.ok);
        TEST_ASSERT_EQUAL_STRING("FAULT", p.fields[4].c_str());
        TEST_ASSERT_EQUAL_STRING(reasons[i].text, p.fields[5].c_str());
    }

    struct OriginCase { CalibrationOrigin origin; const char* text; };
    const OriginCase origins[3] = {
        {CalibrationOrigin::Synthetic, "SYNTHETIC"},
        {CalibrationOrigin::Provisional, "PROVISIONAL"},
        {CalibrationOrigin::Physical, "PHYSICAL"},
    };
    for (uint32_t i = 0; i < 3u; ++i) {
        auto o = makeValidSuccessOutcome(20u + i, 200u + i, 8'000u + i);
        o.measurement->provenance.origin = origins[i].origin;
        o.route->provenance.origin = origins[i].origin;
        SortingEventRecord ev{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(o, ev)));
        char csv[kEventMaxPayloadBytes];
        std::size_t len = 0;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(formatCsvRow(ev, csv, sizeof(csv), len)));
        const auto p = parseSingleCsvRow(csv, len);
        TEST_ASSERT_TRUE(p.ok);
        TEST_ASSERT_EQUAL_STRING(origins[i].text, p.fields[22].c_str());
    }
}

inline void test_single_byte_partial_write_streams_exact_payload() {
    FakeSerialSink sink;
    sink.forceWriteCap = 1u;
    SortingEventLogger logger(sink.port(), {EventLogFormat::CsvRow, 1u, false});
    const auto out = makeValidSuccessOutcome(5u, 55u, 12'345u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(logger.accept(out)));
    const std::string expected = buildExpectedGoldenCsvRow(
        5u, 55u, 12'345u, "SUCCESS", "NONE",
        out.measurement->color, out.measurement->size,
        "SEDANG", "MATANG", "STANDAR", "W3_MATANG", 35.0f,
        true, true, true, 42u, "SYNTHETIC", "RULE_BASELINE_v1");
    unsigned steps = 0;
    EventLogError status = EventLogError::PartialWrite;
    while (status == EventLogError::PartialWrite && steps < 512u) {
        sink.txSpace = 1u;
        status = logger.pump();
        ++steps;
    }
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok), static_cast<uint8_t>(status));
    TEST_ASSERT_EQUAL_UINT(expected.size(), steps);
    TEST_ASSERT_EQUAL_UINT(expected.size(), sink.writeCalls);
    TEST_ASSERT_EQUAL_STRING(expected.c_str(), sink.written.c_str());
    TEST_ASSERT_FALSE(logger.hasPending());
    TEST_ASSERT_EQUAL_UINT32(1u, logger.emittedCount());
}

inline void test_numeric_extremes_nan_infinity_negative_zero_and_rollover() {
    // Reject NaN, +Inf, -Inf, zero/negative diameter, and out-of-spec rawDistanceMm.
    const float badVals[] = {
        std::numeric_limits<float>::quiet_NaN(),
        std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity(),
        -1.0f,
        0.0f
    };
    for (float v : badVals) {
        auto o1 = makeValidSuccessOutcome();
        o1.measurement->size.estimatedDiameterMm = v;
        SortingEventRecord out{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::InvalidOutcome),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(o1, out)));

        auto o2 = makeValidSuccessOutcome();
        o2.measurement->size.rawDistanceMm = v;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::InvalidOutcome),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(o2, out)));
    }
    {
        auto o = makeValidSuccessOutcome();
        o.measurement->size.rawDistanceMm = 19.9f;  // Below 20 mm HC-SR04 dead zone
        SortingEventRecord out{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::InvalidOutcome),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(o, out)));
    }
    {
        auto o = makeValidSuccessOutcome();
        o.measurement->size.rawDistanceMm = 4000.1f;  // Above 4000 mm rated max
        SortingEventRecord out{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::InvalidOutcome),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(o, out)));
    }
    {
        auto o = makeValidSuccessOutcome();
        o.disposition = CycleDisposition::Fault;
        o.reason = CycleReason::Actuator;
        o.guideCommandDeg = std::numeric_limits<float>::quiet_NaN();
        SortingEventRecord out{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::InvalidOutcome),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(o, out)));
    }
    {
        auto o = makeValidSuccessOutcome();
        o.disposition = CycleDisposition::Fault;
        o.reason = CycleReason::Actuator;
        o.guideCommandDeg = std::numeric_limits<float>::infinity();
        SortingEventRecord out{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::InvalidOutcome),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(o, out)));
    }

    // Valid numeric extremes + uint32 timestamp rollover across UINT32_MAX -> 100 + -0.0f normalization.
    CycleOutcome ext = makeValidSuccessOutcome(
        std::numeric_limits<uint32_t>::max(),
        std::numeric_limits<uint32_t>::max(),
        100u,
        MaturityCategory::SetengahMatang,
        SizeCategory::Besar,
        4000.0f,
        4000.0f,
        "EXTREME_v1");
    ext.measurement->color = {65535u, 65535u, 65535u, 65535u, true, std::numeric_limits<uint32_t>::max() - 50u};
    ext.measurement->size.capturedAtMs = std::numeric_limits<uint32_t>::max() - 10u;
    ext.measurement->provenance = {std::numeric_limits<uint32_t>::max(), CalibrationOrigin::Physical};
    ext.route->provenance = ext.measurement->provenance;
    ext.guideCommandDeg = -0.0f;  // Must normalize to 0.0 (not -0.0)

    SortingEventRecord event{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(mapOutcomeToEventRecord(ext, event)));

    char csv[kEventMaxPayloadBytes];
    std::size_t len = 0;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(formatCsvRow(event, csv, sizeof(csv), len)));
    const auto parsed = parseSingleCsvRow(csv, len);
    TEST_ASSERT_TRUE(parsed.ok);
    TEST_ASSERT_EQUAL_UINT(kEventCsvColumnCount, parsed.fields.size());
    TEST_ASSERT_EQUAL_STRING("4294967295", parsed.fields[0].c_str());
    TEST_ASSERT_EQUAL_STRING("4294967295", parsed.fields[1].c_str());
    TEST_ASSERT_EQUAL_STRING("100", parsed.fields[2].c_str());
    TEST_ASSERT_EQUAL_STRING("65535", parsed.fields[6].c_str());
    TEST_ASSERT_EQUAL_STRING("4000.00", parsed.fields[10].c_str());
    TEST_ASSERT_EQUAL_STRING("4000.00", parsed.fields[11].c_str());
    TEST_ASSERT_EQUAL_STRING("400.00", parsed.fields[12].c_str());
    TEST_ASSERT_EQUAL_STRING("0.0", parsed.fields[17].c_str());
    TEST_ASSERT_EQUAL_STRING("4294967295", parsed.fields[21].c_str());
    TEST_ASSERT_EQUAL_STRING("PHYSICAL", parsed.fields[22].c_str());

    char line[kEventMaxPayloadBytes];
    std::size_t lineLen = 0;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(formatEventLine(event, line, sizeof(line), lineLen)));
    const std::string expectedExtLine = buildExpectedGoldenEventLine(
        std::numeric_limits<uint32_t>::max(), std::numeric_limits<uint32_t>::max(), 100u,
        "SUCCESS", "NONE", ext.measurement->color, ext.measurement->size,
        "BESAR", "SETENGAH_MATANG", "NOT_APPLICABLE", "W2_SETENGAH_MATANG", 0.0f,
        true, true, true, std::numeric_limits<uint32_t>::max(), "PHYSICAL", "EXTREME_v1");
    TEST_ASSERT_EQUAL_UINT(expectedExtLine.size(), lineLen);
    TEST_ASSERT_EQUAL_STRING(expectedExtLine.c_str(), line);

    // Negative sub-tenth angle (-0.04f) within tolerance must format as "0.0" / "0.0deg", never "-0.0".
    {
        auto negTiny = ext;
        negTiny.guideCommandDeg = -0.04f;
        SortingEventRecord tinyEv{};
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(mapOutcomeToEventRecord(negTiny, tinyEv)));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(formatCsvRow(tinyEv, csv, sizeof(csv), len)));
        const auto pTiny = parseSingleCsvRow(csv, len);
        TEST_ASSERT_TRUE(pTiny.ok);
        TEST_ASSERT_EQUAL_STRING("0.0", pTiny.fields[17].c_str());

        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(formatEventLine(tinyEv, line, sizeof(line), lineLen)));
        TEST_ASSERT_NOT_NULL(std::strstr(line, "s2_cmd=0.0deg"));
        TEST_ASSERT_NULL(std::strstr(line, "-0.0"));
    }

    // Worst-case payload size: 64 double-quotes in modelVersion (130 escaped CSV bytes) + max field lengths
    // must fit comfortably inside kEventMaxPayloadBytes for both CsvRow and EventLine.
    {
        static const char kWorst64Quotes[65] =
            "\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\""
            "\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"\"";
        auto worst = ext;
        worst.disposition = CycleDisposition::Rejected;
        worst.reason = CycleReason::StartupOccupied;
        worst.guideCommandDeg = -38.0f;
        worst.measurement->provenance.origin = CalibrationOrigin::Provisional;
        worst.route->provenance.origin = CalibrationOrigin::Provisional;
        worst.labels->modelVersion = kWorst64Quotes;
        worst.route->modelVersion = kWorst64Quotes;

        FakeSerialSink csvSink;
        csvSink.txSpace = 1024u;
        SortingEventLogger csvLogger(csvSink.port(), {EventLogFormat::CsvRow, 128u, false});
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(csvLogger.accept(worst)));
        while (csvLogger.pump() == EventLogError::PartialWrite) {
            csvSink.txSpace = 1024u;
        }
        TEST_ASSERT_EQUAL_UINT32(1u, csvLogger.emittedCount());
        const auto pWorst = parseSingleCsvRow(csvSink.written.c_str(), csvSink.written.size());
        TEST_ASSERT_TRUE(pWorst.ok);
        TEST_ASSERT_EQUAL_UINT(kEventCsvColumnCount, pWorst.fields.size());
        TEST_ASSERT_EQUAL_STRING(kWorst64Quotes, pWorst.fields[23].c_str());

        FakeSerialSink lineSink;
        lineSink.txSpace = 1024u;
        SortingEventLogger lineLogger(lineSink.port(), {EventLogFormat::EventLine, 128u, false});
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(lineLogger.accept(worst)));
        while (lineLogger.pump() == EventLogError::PartialWrite) {
            lineSink.txSpace = 1024u;
        }
        TEST_ASSERT_EQUAL_UINT32(1u, lineLogger.emittedCount());
        const std::string expectedWorstLine = buildExpectedGoldenEventLine(
            std::numeric_limits<uint32_t>::max(), std::numeric_limits<uint32_t>::max(), 100u,
            "REJECTED", "STARTUP_OCCUPIED", worst.measurement->color, worst.measurement->size,
            "BESAR", "SETENGAH_MATANG", "NOT_APPLICABLE", "W2_SETENGAH_MATANG", -38.0f,
            true, true, true, std::numeric_limits<uint32_t>::max(), "PROVISIONAL", kWorst64Quotes);
        TEST_ASSERT_EQUAL_STRING(expectedWorstLine.c_str(), lineSink.written.c_str());
    }
}

inline void test_csv_escaping_and_exact_buffer_boundaries() {
    const char* trickyVersion = "RF,\"v1.2\",cal";
    const auto outcome = makeValidSuccessOutcome(
        3u, 30u, 9'500u, MaturityCategory::Matang, SizeCategory::Besar, 95.0f, 85.0f, trickyVersion);

    SortingEventRecord event{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(mapOutcomeToEventRecord(outcome, event)));

    char csv[kEventMaxPayloadBytes];
    std::size_t exactLen = 0;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(formatCsvRow(event, csv, sizeof(csv), exactLen)));

    const std::string expected = buildExpectedGoldenCsvRow(
        3u, 30u, 9'500u, "SUCCESS", "NONE",
        outcome.measurement->color, outcome.measurement->size,
        "BESAR", "MATANG", "PREMIUM", "W3_MATANG", 35.0f,
        true, true, true, 42u, "SYNTHETIC", trickyVersion);
    TEST_ASSERT_EQUAL_UINT(expected.size(), exactLen);
    TEST_ASSERT_EQUAL_STRING(expected.c_str(), csv);

    const auto parsed = parseSingleCsvRow(csv, exactLen);
    TEST_ASSERT_TRUE(parsed.ok);
    TEST_ASSERT_EQUAL_UINT(kEventCsvColumnCount, parsed.fields.size());
    TEST_ASSERT_EQUAL_STRING(trickyVersion, parsed.fields[23].c_str());

    // Exact buffer boundary for CSV row.
    char exactBuf[kEventMaxPayloadBytes];
    std::memset(exactBuf, 'Q', sizeof(exactBuf));
    std::size_t len = 0;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(formatCsvRow(event, exactBuf, exactLen + 1u, len)));
    TEST_ASSERT_EQUAL_UINT(exactLen, len);
    TEST_ASSERT_EQUAL_STRING(expected.c_str(), exactBuf);

    // One byte too small -> BufferTooSmall, zero silent truncation, buffer cleared.
    std::strcpy(exactBuf, "PREVIOUS_VALID_ROW");
    len = 999u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::BufferTooSmall),
                            static_cast<uint8_t>(formatCsvRow(event, exactBuf, exactLen, len)));
    TEST_ASSERT_EQUAL_UINT(0u, len);
    TEST_ASSERT_EQUAL_CHAR('\0', exactBuf[0]);

    // Same exact boundary check for formatEventLine.
    char lineBuf[kEventMaxPayloadBytes];
    std::size_t lineLen = 0;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(formatEventLine(event, lineBuf, sizeof(lineBuf), lineLen)));
    std::size_t lineExact = 0;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(formatEventLine(event, exactBuf, lineLen + 1u, lineExact)));
    TEST_ASSERT_EQUAL_UINT(lineLen, lineExact);

    std::strcpy(exactBuf, "PREVIOUS_VALID_LINE");
    lineExact = 55u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::BufferTooSmall),
                            static_cast<uint8_t>(formatEventLine(event, exactBuf, lineLen, lineExact)));
    TEST_ASSERT_EQUAL_UINT(0u, lineExact);
    TEST_ASSERT_EQUAL_CHAR('\0', exactBuf[0]);
}

inline void test_sink_bounded_partial_writes_errors_backpressure_duplicates_and_reset() {
    // 1. Invalid configuration fails closed.
    {
        FakeSerialSink sink;
        SortingEventLogger badZero(sink.port(), {EventLogFormat::CsvRow, 0u, false});
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::InvalidConfig),
                                static_cast<uint8_t>(badZero.accept(makeValidSuccessOutcome())));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::InvalidConfig),
                                static_cast<uint8_t>(badZero.pump()));

        SortingEventLogger badFmt(sink.port(), {static_cast<EventLogFormat>(77), 32u, false});
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::InvalidConfig),
                                static_cast<uint8_t>(badFmt.accept(makeValidSuccessOutcome())));
    }

    // 2. Unbound sink reports SinkUnavailable and preserves pending payload.
    {
        SortingEventLogger unbound(SerialOutputPort{});
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                static_cast<uint8_t>(unbound.accept(makeValidSuccessOutcome(1u))));
        TEST_ASSERT_TRUE(unbound.hasPending());
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::SinkUnavailable),
                                static_cast<uint8_t>(unbound.pump()));
        TEST_ASSERT_TRUE(unbound.hasPending());
    }

    // 3. Unavailable, full buffer, partial writes (bounded <= maxBytesPerPump), SinkError retry, and completion.
    FakeSerialSink sink;
    EventLoggerConfig cfg{};
    cfg.format = EventLogFormat::CsvRow;
    cfg.maxBytesPerPump = 16u;
    cfg.emitCsvHeaderFirst = false;
    SortingEventLogger logger(sink.port(), cfg);

    const auto out1 = makeValidSuccessOutcome(1u, 10u, 5'000u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(logger.accept(out1)));
    TEST_ASSERT_TRUE(logger.hasPending());
    TEST_ASSERT_TRUE(logger.hasPendingRecord());
    TEST_ASSERT_EQUAL_UINT32(1u, logger.lastAcceptedCycleId());
    TEST_ASSERT_EQUAL_UINT32(0u, logger.lastCompletedCycleId());

    // Busy while pending.
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Busy),
                            static_cast<uint8_t>(logger.accept(makeValidSuccessOutcome(2u, 11u, 6'000u))));
    TEST_ASSERT_EQUAL_UINT32(1u, logger.lastAcceptedCycleId());

    // Serial unavailable -> 0 writes, pending preserved.
    sink.isReady = false;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::SinkUnavailable),
                            static_cast<uint8_t>(logger.pump()));
    TEST_ASSERT_EQUAL_UINT(0u, sink.writeCalls);

    // Serial ready but buffer full (txSpace == 0) -> PartialWrite, 0 writes.
    sink.isReady = true;
    sink.txSpace = 0u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::PartialWrite),
                            static_cast<uint8_t>(logger.pump()));
    TEST_ASSERT_EQUAL_UINT(0u, sink.writeCalls);

    // SinkError: ready & space > 0, but write returns 0 -> SinkError, pending intact.
    sink.txSpace = 64u;
    sink.failNextWriteZero = true;
    const std::size_t remBeforeErr = logger.pendingBytesRemaining();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::SinkError),
                            static_cast<uint8_t>(logger.pump()));
    TEST_ASSERT_EQUAL_UINT(remBeforeErr, logger.pendingBytesRemaining());
    TEST_ASSERT_TRUE(logger.hasPending());

    // SinkError: write reports > requested length -> SinkError, pending intact.
    sink.corruptWriteOversize = true;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::SinkError),
                            static_cast<uint8_t>(logger.pump()));
    TEST_ASSERT_EQUAL_UINT(remBeforeErr, logger.pendingBytesRemaining());
    TEST_ASSERT_TRUE(logger.hasPending());

    // Partial write 7 bytes at a time across retries until complete.
    sink.forceWriteCap = 7u;
    EventLogError status = EventLogError::PartialWrite;
    unsigned pumps = 0;
    while (status == EventLogError::PartialWrite && pumps < 64u) {
        sink.txSpace = 20u;
        status = logger.pump();
        ++pumps;
    }
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok), static_cast<uint8_t>(status));
    TEST_ASSERT_FALSE(logger.hasPending());
    TEST_ASSERT_EQUAL_UINT(0u, logger.pendingBytesRemaining());
    TEST_ASSERT_EQUAL_UINT32(1u, logger.lastCompletedCycleId());
    TEST_ASSERT_EQUAL_UINT32(1u, logger.emittedCount());
    for (std::size_t req : sink.writeRequestSizes) {
        TEST_ASSERT_TRUE(req > 0u && req <= cfg.maxBytesPerPump);
    }

    const std::string expected1 = buildExpectedGoldenCsvRow(
        1u, 10u, 5'000u, "SUCCESS", "NONE",
        out1.measurement->color, out1.measurement->size,
        "SEDANG", "MATANG", "STANDAR", "W3_MATANG", 35.0f,
        true, true, true, 42u, "SYNTHETIC", "RULE_BASELINE_v1");
    TEST_ASSERT_EQUAL_STRING(expected1.c_str(), sink.written.c_str());

    // Duplicate & stale cycleId rejected; invalid outcome does not advance lastAcceptedCycleId.
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::DuplicateCycle),
                            static_cast<uint8_t>(logger.accept(out1)));
    auto badOut = makeValidSuccessOutcome(2u, 11u, 6'000u);
    badOut.measurement->complete = false;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::InvalidOutcome),
                            static_cast<uint8_t>(logger.accept(badOut)));
    TEST_ASSERT_EQUAL_UINT32(1u, logger.lastAcceptedCycleId());

    // Rollover UINT32_MAX -> 1 accepted, then replay UINT32_MAX rejected.
    logger.resetSession();
    TEST_ASSERT_EQUAL_UINT32(0u, logger.lastAcceptedCycleId());
    TEST_ASSERT_EQUAL_UINT32(0u, logger.emittedCount());
    sink.written.clear();
    sink.forceWriteCap.reset();
    sink.txSpace = 512u;

    const auto rollMax = makeValidSuccessOutcome(std::numeric_limits<uint32_t>::max(), 50u, 10'000u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(logger.accept(rollMax)));
    while (logger.pump() == EventLogError::PartialWrite) {
        sink.txSpace = 512u;
    }
    TEST_ASSERT_EQUAL_UINT32(std::numeric_limits<uint32_t>::max(), logger.lastCompletedCycleId());

    const auto rollOne = makeValidSuccessOutcome(1u, 51u, 11'000u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(logger.accept(rollOne)));
    // Explicit discardPending drops buffered event without crediting emittedCount or allowing replay.
    logger.discardPending();
    TEST_ASSERT_FALSE(logger.hasPending());
    TEST_ASSERT_EQUAL_UINT32(1u, logger.emittedCount());
    TEST_ASSERT_EQUAL_UINT32(1u, logger.lastAcceptedCycleId());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::DuplicateCycle),
                            static_cast<uint8_t>(logger.accept(rollOne)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::DuplicateCycle),
                            static_cast<uint8_t>(logger.accept(rollMax)));

    // Header queueing + Busy guard + EventLine rejects queueCsvHeader + exact EventLine golden match.
    logger.resetSession();
    sink.written.clear();
    sink.txSpace = 512u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(logger.queueCsvHeader()));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Busy),
                            static_cast<uint8_t>(logger.queueCsvHeader()));
    TEST_ASSERT_TRUE(logger.hasPending());
    TEST_ASSERT_FALSE(logger.hasPendingRecord());
    while (logger.pump() == EventLogError::PartialWrite) {
        sink.txSpace = 512u;
    }
    TEST_ASSERT_TRUE(logger.headerEmitted());
    TEST_ASSERT_EQUAL_UINT32(0u, logger.emittedCount());
    TEST_ASSERT_EQUAL_STRING((std::string(kEventCsvHeader) + "\n").c_str(), sink.written.c_str());

    FakeSerialSink lineSink;
    lineSink.txSpace = 512u;
    SortingEventLogger lineLogger(lineSink.port(), {EventLogFormat::EventLine, 64u, false});
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::InvalidConfig),
                            static_cast<uint8_t>(lineLogger.queueCsvHeader()));
    TEST_ASSERT_FALSE(lineLogger.hasPending());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(lineLogger.accept(out1)));
    while (lineLogger.pump() == EventLogError::PartialWrite) {
        lineSink.txSpace = 512u;
    }
    TEST_ASSERT_EQUAL_UINT32(1u, lineLogger.emittedCount());
    const std::string expectedLine1 = buildExpectedGoldenEventLine(
        1u, 10u, 5'000u, "SUCCESS", "NONE",
        out1.measurement->color, out1.measurement->size,
        "SEDANG", "MATANG", "STANDAR", "W3_MATANG", 35.0f,
        true, true, true, 42u, "SYNTHETIC", "RULE_BASELINE_v1");
    TEST_ASSERT_EQUAL_STRING(expectedLine1.c_str(), lineSink.written.c_str());
}

}  // namespace event_log_test
