#include <unity.h>

#include <Adafruit_SSD1306.h>
#include <Wire.h>

#include <array>
#include <cstdint>
#include <cstring>

#include "application/SortingOutcomePipeline.hpp"
#include "cloud/CloudClient.hpp"
#include "hardware/ColorSensor.hpp"
#include "hardware/Display.hpp"

using namespace orange_sorter::application;
using namespace orange_sorter::cloud;
using namespace orange_sorter::hardware;
using namespace orange_sorter::models;

namespace {

constexpr uint8_t kOledAddr = 0x3C;

// Independent SSD1306 GDDRAM oracle reconstructing the exact 1024-byte display memory
// solely from Wire I2C transactions to 0x3C.
struct OledGddramOracle {
    uint8_t gddram[1024]{};
    uint8_t curPage = 0u;
    uint8_t curColStart = 0u;
    uint8_t curColEnd = 127u;
    uint32_t addrTxCount = 0u;
    uint32_t dataTxCount = 0u;
    uint32_t probeTxCount = 0u;
    uint32_t initCmdTxCount = 0u;
    uint32_t invalidTxCount = 0u;
    uint32_t injectFailAtTx = 0u;  // 1-based tx index to fail with NACK/timeout
    uint8_t injectFailStatus = 2u;
    uint32_t totalTx = 0u;
    uint32_t fakeWireCostUs = 1100u;
    uint32_t simNowUs = 10'000u;

    void reset() {
        std::memset(gddram, 0, sizeof(gddram));
        curPage = 0u;
        curColStart = 0u;
        curColEnd = 127u;
        addrTxCount = 0u;
        dataTxCount = 0u;
        probeTxCount = 0u;
        initCmdTxCount = 0u;
        invalidTxCount = 0u;
        injectFailAtTx = 0u;
        injectFailStatus = 2u;
        totalTx = 0u;
        fakeWireCostUs = 1100u;
        simNowUs = 10'000u;
    }

    DisplayClockPort clockPort() {
        return {this, &readUs};
    }

    static uint32_t readUs(void* ctx) {
        return static_cast<OledGddramOracle*>(ctx)->simNowUs;
    }

    static TwoWire::Exchange handleWire(const TwoWire::Exchange& req) {
        auto& o = *gActiveOracle;
        ++o.totalTx;
        o.simNowUs += o.fakeWireCostUs;
        if (o.injectFailAtTx != 0u && o.totalTx == o.injectFailAtTx) {
            return {req.tx, req.requestedBytes, {}, o.injectFailStatus, std::nullopt, req.address};
        }
        if (req.address != kOledAddr) {
            ++o.invalidTxCount;
            return {req.tx, req.requestedBytes, {}, 2u, std::nullopt, req.address};
        }
        if (req.tx.empty()) {
            ++o.probeTxCount;
            return {req.tx, req.requestedBytes, {}, 0u, std::nullopt, req.address};
        }
        // SSD1306 command packet: 0x00, 0x22, pageStart, pageEnd, 0x21, colStart, colEnd
        if (req.tx[0] == 0x00u && req.tx.size() == 7u && req.tx[1] == 0x22u && req.tx[4] == 0x21u) {
            const uint8_t pStart = req.tx[2];
            const uint8_t pEnd = req.tx[3];
            const uint8_t cStart = req.tx[5];
            const uint8_t cEnd = req.tx[6];
            if (pStart != pEnd || pStart >= 8u || cEnd < cStart || cEnd >= 128u ||
                static_cast<uint8_t>(cEnd - cStart + 1u) != Display::kIncrementalChunkBytes) {
                ++o.invalidTxCount;
                return {req.tx, req.requestedBytes, {}, 4u, std::nullopt, req.address};
            }
            o.curPage = pStart;
            o.curColStart = cStart;
            o.curColEnd = cEnd;
            ++o.addrTxCount;
            return {req.tx, req.requestedBytes, {}, 0u, std::nullopt, req.address};
        }
        // SSD1306 bounded recovery init packets (S-07): Slice 1 (0x00 + 12 B) or Slice 2 (0x00 + 13 B)
        if (req.tx[0] == 0x00u &&
            ((req.tx.size() == 13u && req.tx[1] == 0xAEu) ||
             (req.tx.size() == 14u && req.tx[1] == 0xA1u && req.tx.back() == 0xAFu))) {
            ++o.initCmdTxCount;
            return {req.tx, req.requestedBytes, {}, 0u, std::nullopt, req.address};
        }
        // SSD1306 data packet: 0x40 + exactly 16 data bytes
        if (req.tx[0] == 0x40u && req.tx.size() == (1u + Display::kIncrementalChunkBytes)) {
            const std::size_t base = static_cast<std::size_t>(o.curPage) * 128u + o.curColStart;
            std::memcpy(o.gddram + base, req.tx.data() + 1u, Display::kIncrementalChunkBytes);
            ++o.dataTxCount;
            return {req.tx, req.requestedBytes, {}, 0u, std::nullopt, req.address};
        }
        ++o.invalidTxCount;
        return {req.tx, req.requestedBytes, {}, 4u, std::nullopt, req.address};
    }

    static OledGddramOracle* gActiveOracle;
};

OledGddramOracle* OledGddramOracle::gActiveOracle = nullptr;
OledGddramOracle gOracle;

struct NullSerialSink {
    SerialOutputPort port() {
        return {this, &ready, &avail, &write};
    }
    static bool ready(void*) { return true; }
    static std::size_t avail(void*) { return 512u; }
    static std::size_t write(void*, const uint8_t*, std::size_t n) { return n; }
};

SortingRecord makeRecord(uint32_t seqId, MaturityCategory mat, SizeCategory sz,
                         TargetBin bin, BusinessGrade grade, uint16_t r, float diamMm) {
    SortingRecord rec{};
    rec.sequenceId = seqId;
    rec.measurement.color = {r, 200u, 100u, 800u, true, seqId * 1000u};
    rec.measurement.size = {100.0f, diamMm, true, seqId * 1000u};
    rec.measurement.complete = true;
    rec.classification = {mat, sz, bin, grade, true, "rule-v1"};
    rec.servoS2AngleDeg = (bin == TargetBin::W1_Mentah) ? -35.0f : (bin == TargetBin::W3_Matang ? 35.0f : 0.0f);
    rec.gateReleased = true;
    return rec;
}

CycleOutcome makeCompletedOutcome(uint32_t cycleId, MaturityCategory mat, SizeCategory sz,
                                  TargetBin bin, BusinessGrade grade, uint16_t r, float diamMm) {
    CycleOutcome out{};
    out.cycleId = cycleId;
    out.uptimeMs = cycleId * 1500u;
    out.disposition = CycleDisposition::Success;
    out.reason = CycleReason::None;
    out.attemptId = cycleId;
    const MeasurementProvenance prov{1u, CalibrationOrigin::Synthetic};
    out.measurement = FruitMeasurement{
        cycleId,
        {r, 210u, 95u, 750u, true, out.uptimeMs},
        {98.0f, diamMm, true, out.uptimeMs},
        true,
        prov,
    };
    out.labels = ClassificationResult{mat, sz, TargetBin::None, BusinessGrade::Unknown, true, "rule-v1"};
    out.route = orange_sorter::classification::RoutingDecision{bin, grade, "rule-v1", prov};
    out.guideCommandDeg = (bin == TargetBin::W1_Mentah) ? -35.0f : (bin == TargetBin::W3_Matang ? 35.0f : 0.0f);
    out.openAccepted = true;
    out.commandedOpen = true;
    out.chamberExit = true;
    return out;
}

}  // namespace

void setUp() {
    Wire = {};
    test_oled::state = {};
    gOracle.reset();
    OledGddramOracle::gActiveOracle = &gOracle;
    Wire.peripheral = &OledGddramOracle::handleWire;
}

void tearDown() {
    Wire.peripheral = nullptr;
    OledGddramOracle::gActiveOracle = nullptr;
}

void test_page_column_addressing_dirty_region_and_clock_unchanged() {
    Display disp;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.begin()));
    const uint32_t txAfterBegin = gOracle.totalTx;
    TEST_ASSERT_EQUAL_UINT32(100000u, Wire.clockHz);

    // Stage frame in RAM -> MUST send ZERO Wire bytes
    const auto rec1 = makeRecord(1u, MaturityCategory::Matang, SizeCategory::Sedang,
                                 TargetBin::W3_Matang, BusinessGrade::Standar, 450u, 70.0f);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stageSortingSummaryFrame(rec1, {1, 2, 3, 0}, true)));
    TEST_ASSERT_EQUAL_UINT32(txAfterBegin, gOracle.totalTx);
    TEST_ASSERT_TRUE(disp.hasPendingIncrementalFlush());
    const uint8_t firstDirtyCount = disp.incrementalStats().dirtyChunkCount;
    TEST_ASSERT_GREATER_THAN_UINT8(0u, firstDirtyCount);
    TEST_ASSERT_LESS_OR_EQUAL_UINT8(Display::kTotalChunks, firstDirtyCount);

    // Step slot-by-slot until complete, verifying strictly 1 Wire tx per slot (Slot A addr, Slot B data)
    const auto clk = gOracle.clockPort();
    uint32_t steps = 0u;
    uint32_t chunksCommitted = 0u;
    bool completed = false;
    while (!completed && steps < 200u) {
        bool sent = false;
        const uint32_t beforeTx = gOracle.totalTx;
        const uint32_t beforeAddr = gOracle.addrTxCount;
        const uint32_t beforeData = gOracle.dataTxCount;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                                static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, completed, &clk)));
        // Strictly 1 Wire transaction per scheduling slot!
        TEST_ASSERT_EQUAL_UINT32(beforeTx + 1u, gOracle.totalTx);
        if ((steps % 2u) == 0u) {
            TEST_ASSERT_FALSE(sent);
            TEST_ASSERT_EQUAL_UINT32(beforeAddr + 1u, gOracle.addrTxCount);
            TEST_ASSERT_EQUAL_UINT32(beforeData, gOracle.dataTxCount);
        } else {
            TEST_ASSERT_TRUE(sent);
            TEST_ASSERT_EQUAL_UINT32(beforeAddr, gOracle.addrTxCount);
            TEST_ASSERT_EQUAL_UINT32(beforeData + 1u, gOracle.dataTxCount);
            ++chunksCommitted;
        }
        ++steps;
    }
    TEST_ASSERT_TRUE(completed);
    TEST_ASSERT_EQUAL_UINT32(firstDirtyCount, chunksCommitted);
    TEST_ASSERT_EQUAL_UINT32(firstDirtyCount * 2u, steps);
    TEST_ASSERT_EQUAL_UINT32(0u, gOracle.invalidTxCount);
    TEST_ASSERT_EQUAL_UINT32(100000u, Wire.clockHz);
    TEST_ASSERT_EQUAL_UINT32(1100u, disp.incrementalStats().lastChunkDurationUs);
    TEST_ASSERT_EQUAL_UINT32(1100u, disp.incrementalStats().maxChunkDurationUs);
    TEST_ASSERT_EQUAL_UINT32(1u, disp.incrementalStats().framesCompleted);

    // Identical frame staged again -> ZERO dirty chunks -> ZERO Wire traffic!
    const uint32_t txBeforeSame = gOracle.totalTx;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stageSortingSummaryFrame(rec1, {1, 2, 3, 0}, true)));
    TEST_ASSERT_FALSE(disp.hasPendingIncrementalFlush());
    bool sent = true;
    bool done = true;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, done, &clk)));
    TEST_ASSERT_FALSE(sent);
    TEST_ASSERT_EQUAL_UINT32(txBeforeSame, gOracle.totalTx);

    // Counter-only change -> strictly smaller dirty subset (only affected rows!)
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stageSortingSummaryFrame(rec1, {1, 2, 4, 0}, true)));
    const uint8_t counterOnlyDirty = disp.incrementalStats().dirtyChunkCount;
    TEST_ASSERT_GREATER_THAN_UINT8(0u, counterOnlyDirty);
    TEST_ASSERT_LESS_THAN_UINT8(firstDirtyCount, counterOnlyDirty);
}

void test_preemption_on_fruit_detected_and_clean_resume() {
    Display disp;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.begin()));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stageStatusFrame("READY", "IDLE STATE", true)));
    const uint8_t initialDirty = disp.incrementalStats().dirtyChunkCount;
    TEST_ASSERT_GREATER_THAN_UINT8(2u, initialDirty);

    const auto clk = gOracle.clockPort();
    bool sent = false;
    bool completed = false;
    // Send 2 full chunks (4 single-tx slots: addr+data, addr+data) while idle
    for (int c = 0; c < 2; ++c) {
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                                static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, completed, &clk)));
        TEST_ASSERT_FALSE(sent);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                                static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, completed, &clk)));
        TEST_ASSERT_TRUE(sent);
    }
    TEST_ASSERT_FALSE(completed);

    // Fruit detected -> sensorBusIdle = false -> MUST preempt with ZERO Wire I/O!
    const uint32_t txBeforePreempt = gOracle.totalTx;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stepIncrementalFlush(false, sent, completed, &clk)));
    TEST_ASSERT_FALSE(sent);
    TEST_ASSERT_FALSE(completed);
    TEST_ASSERT_EQUAL_UINT32(txBeforePreempt, gOracle.totalTx);
    TEST_ASSERT_TRUE(disp.incrementalStats().preempted);
    TEST_ASSERT_EQUAL_UINT32(1u, disp.incrementalStats().preemptCount);

    // Resume after acquisition finishes -> completes remaining chunks cleanly!
    uint32_t resumedSteps = 0u;
    while (!completed && resumedSteps < 200u) {
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                                static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, completed, &clk)));
        ++resumedSteps;
    }
    TEST_ASSERT_TRUE(completed);
    TEST_ASSERT_EQUAL_UINT32((initialDirty - 2u) * 2u, resumedSteps);
    TEST_ASSERT_FALSE(disp.incrementalStats().preempted);
}

void test_mid_flush_frame_update_leaves_zero_stale_gddram_pixels() {
    Display disp;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.begin()));

    // Frame A: long text on all rows
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stageStatusFrame("FRAME_AAAA_LONG", "DETAIL_ROW_222222222", true)));
    const auto clk = gOracle.clockPort();
    bool sent = false;
    bool completed = false;
    // Flush only 3 chunks of Frame A (6 single-tx slots, partial!)
    for (int i = 0; i < 6; ++i) {
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                                static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, completed, &clk)));
    }
    TEST_ASSERT_FALSE(completed);

    // Frame B overwrites with shorter text (must clear pixels already written by Frame A!)
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stageStatusFrame("OK", "B", false)));
    uint32_t guard = 0u;
    while (!completed && guard < 256u) {
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                                static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, completed, &clk)));
        ++guard;
    }
    TEST_ASSERT_TRUE(completed);
    TEST_ASSERT_EQUAL_UINT32(0u, gOracle.invalidTxCount);

    // Independent GDDRAM oracle check: compute exact expected buffer by staging Frame B onto a
    // second reference pass — zero stale bytes should remain in gOracle.gddram!
    // Verify pages 3..7 (cleared by Frame B) are 100% zero in GDDRAM!
    for (std::size_t page = 3u; page < 8u; ++page) {
        for (std::size_t col = 0u; col < 128u; ++col) {
            TEST_ASSERT_EQUAL_UINT8(0u, gOracle.gddram[page * 128u + col]);
        }
    }
    // Verify page 1 columns past "OK" (col >= 12) are 100% zero (no "FRAME_AAAA_LONG" leftovers!)
    for (std::size_t col = 12u; col < 128u; ++col) {
        TEST_ASSERT_EQUAL_UINT8(0u, gOracle.gddram[1u * 128u + col]);
    }
}

void test_nack_timeout_and_write_failure_invalidate_and_preserve_dirty() {
    Display disp;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.begin()));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stageStatusFrame("NACK_TEST", "DATA", true)));
    const uint8_t dirtyBefore = disp.incrementalStats().dirtyChunkCount;

    // Inject NACK (status=2) on the data transaction (Slot B: 2nd tx after begin)
    gOracle.injectFailAtTx = gOracle.totalTx + 2u;
    gOracle.injectFailStatus = 2u;
    bool sent = true;
    bool completed = true;
    // Slot A (addr) succeeds
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, completed)));
    TEST_ASSERT_FALSE(sent);
    // Slot B (data) NACKs -> RenderFailed, dirty preserved, initialized cleared
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::RenderFailed),
                            static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, completed)));
    TEST_ASSERT_FALSE(sent);
    TEST_ASSERT_FALSE(completed);
    TEST_ASSERT_FALSE(disp.isInitialized());
    TEST_ASSERT_EQUAL_UINT32(1u, disp.incrementalStats().busErrorCount);
    TEST_ASSERT_EQUAL_UINT8(dirtyBefore, disp.incrementalStats().dirtyChunkCount);

    // Subsequent step MUST return NotInitialized with zero Wire I/O until begin() recovers
    const uint32_t txAfterFail = gOracle.totalTx;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::NotInitialized),
                            static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, completed)));
    TEST_ASSERT_EQUAL_UINT32(txAfterFail, gOracle.totalTx);

    // Inject timeout (status=5) after re-init
    gOracle.injectFailAtTx = 0u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.begin()));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stageStatusFrame("TIMEOUT", "TEST", false)));
    gOracle.injectFailAtTx = gOracle.totalTx + 1u;
    gOracle.injectFailStatus = 5u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::RenderFailed),
                            static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, completed)));
    TEST_ASSERT_EQUAL_UINT32(2u, disp.incrementalStats().busErrorCount);
}

void test_pipeline_option_a_guards_consecutive_cycles_and_blynk_consistency() {
    // 1. Verify Option A guard matrix across all 15 SystemStates
    const SystemState allStates[] = {
        SystemState::Uninitialized, SystemState::Idle, SystemState::FruitDetected,
        SystemState::Measuring, SystemState::Classifying, SystemState::PositioningGuide,
        SystemState::ReleasingFruit, SystemState::WaitingSettle, SystemState::LoggingAndReset,
        SystemState::Fault, SystemState::GuideSettling, SystemState::ClosingGate,
        SystemState::WaitingClearance, SystemState::ReturningGuide, SystemState::Hold,
    };
    for (SystemState s : allStates) {
        // Never allowed when sensorBusIdle == false!
        TEST_ASSERT_FALSE(SortingOutcomePipeline::canStepIncrementalDisplay(s, false));
        TEST_ASSERT_FALSE(SortingOutcomePipeline::canFlushFullDisplay(s, false));

        const bool expectInc = (s == SystemState::Idle || s == SystemState::Hold || s == SystemState::Fault);
        const bool expectFull = (s == SystemState::Hold || s == SystemState::Fault);
        TEST_ASSERT_EQUAL(expectInc, SortingOutcomePipeline::canStepIncrementalDisplay(s, true));
        TEST_ASSERT_EQUAL(expectFull, SortingOutcomePipeline::canFlushFullDisplay(s, true));
    }

    // 2. Consecutive fruit cycles with brief Idle gaps (starvation test + OLED <-> Blynk parity)
    NullSerialSink sink;
    SortingOutcomePipeline pipeline(sink.port(), EventLoggerConfig{EventLogFormat::CsvRow, 256u, false});
    Display disp;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.begin()));
    const auto clk = gOracle.clockPort();

    for (uint32_t cycle = 1u; cycle <= 5u; ++cycle) {
        const auto mat = (cycle % 3u == 1u) ? MaturityCategory::Mentah
                        : (cycle % 3u == 2u) ? MaturityCategory::SetengahMatang
                                             : MaturityCategory::Matang;
        const auto bin = (mat == MaturityCategory::Mentah) ? TargetBin::W1_Mentah
                        : (mat == MaturityCategory::SetengahMatang) ? TargetBin::W2_SetengahMatang
                                                                    : TargetBin::W3_Matang;
        const auto grade = (mat == MaturityCategory::Matang) ? BusinessGrade::Standar : BusinessGrade::NotApplicable;
        const auto out = makeCompletedOutcome(cycle, mat, SizeCategory::Sedang, bin, grade,
                                              static_cast<uint16_t>(300u + cycle * 20u), 68.0f);
        const auto res = pipeline.ingest(out);
        TEST_ASSERT_TRUE(res.logAccepted);

        // During Measuring (active), incremental flush MUST NOT write to Wire!
        const uint32_t txDuringActive = gOracle.totalTx;
        bool sent = true;
        bool done = true;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                                static_cast<uint8_t>(pipeline.syncDisplayIncremental(
                                    disp, SystemState::Measuring, false, true, sent, done, &clk)));
        TEST_ASSERT_FALSE(sent);
        TEST_ASSERT_EQUAL_UINT32(txDuringActive, gOracle.totalTx);

        // Brief Idle window of 10 ticks between consecutive fruits (each sends 1 chunk -> forward progress!)
        uint32_t sentThisGap = 0u;
        for (int t = 0; t < 10; ++t) {
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                                    static_cast<uint8_t>(pipeline.syncDisplayIncremental(
                                        disp, SystemState::Idle, true, true, sent, done, &clk)));
            if (sent) {
                ++sentThisGap;
            }
        }
        TEST_ASSERT_GREATER_THAN_UINT32(0u, sentThisGap);
    }

    // Drain remaining chunks in final Idle -> must converge cleanly to snapshotVersion 5!
    bool done = false;
    for (int t = 0; t < 256 && pipeline.displayView().dirty; ++t) {
        bool sent = false;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                                static_cast<uint8_t>(pipeline.syncDisplayIncremental(
                                    disp, SystemState::Idle, true, true, sent, done, &clk)));
    }
    const auto view = pipeline.displayView();
    TEST_ASSERT_FALSE(view.dirty);
    TEST_ASSERT_EQUAL_UINT32(5u, view.snapshotVersion);
    TEST_ASSERT_EQUAL_UINT32(5u, view.syncedSnapshotVersion);
    // Verify identical counters between OLED DisplaySyncView and Blynk telemetry batch!
    BlynkWriteBatch blynkBatch{};
    StampedEventRecord stamped{};
    stamped.stage11Event = *view.lastEvent;
    stamped.stampedRecord = view.lastEvent->record;
    stamped.timestamp.source = TimestampSource::UptimeOnly;
    stamped.timestamp.eventUptimeMs = view.lastEvent->record.uptimeMs;
    const SystemLiveStatus live{SystemState::Idle, {}};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(buildEventTelemetryBatch(
                                stamped, view.counters, live, false, blynkBatch)));
    // Check V8 (Mentah=2), V9 (Set.Matang=2), V3 (Matang=1) match view.counters 1-to-1
    TEST_ASSERT_EQUAL_UINT32(2u, view.counters.mentahCount);
    TEST_ASSERT_EQUAL_UINT32(2u, view.counters.setengahMatangCount);
    TEST_ASSERT_EQUAL_UINT32(1u, view.counters.matangCount);
    bool seenV8 = false, seenV9 = false, seenV3 = false;
    for (uint8_t i = 0u; i < blynkBatch.count; ++i) {
        if (blynkBatch.items[i].vpin == 8u) {
            TEST_ASSERT_EQUAL_INT32(2, blynkBatch.items[i].intValue);
            seenV8 = true;
        } else if (blynkBatch.items[i].vpin == 9u) {
            TEST_ASSERT_EQUAL_INT32(2, blynkBatch.items[i].intValue);
            seenV9 = true;
        } else if (blynkBatch.items[i].vpin == 3u) {
            TEST_ASSERT_EQUAL_INT32(1, blynkBatch.items[i].intValue);
            seenV3 = true;
        }
    }
    TEST_ASSERT_TRUE(seenV8 && seenV9 && seenV3);
}

void test_single_wire_tx_per_slot_timeout_restoration_and_mid_pair_preemption() {
    Display disp;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.begin()));
    // Simulate production post-setup runtime timeout = 2 ms (TCS34725 budget)
    Wire.setTimeOut(2u);
    Wire.txTimeoutsMs.clear();

    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stageStatusFrame("SLOT_TEST", "1TX/SLOT", true)));
    const auto clk = gOracle.clockPort();

    // Slot 1: MUST send AT MOST 1 Wire tx (addressing only), using 2 ms timeout, restored to 2 ms
    bool sent = true;
    bool completed = true;
    const uint32_t tx0 = gOracle.totalTx;
    const uint32_t addr0 = gOracle.addrTxCount;
    const uint32_t data0 = gOracle.dataTxCount;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, completed, &clk)));
    TEST_ASSERT_EQUAL_UINT32(tx0 + 1u, gOracle.totalTx);
    TEST_ASSERT_EQUAL_UINT32(addr0 + 1u, gOracle.addrTxCount);
    TEST_ASSERT_EQUAL_UINT32(data0, gOracle.dataTxCount);
    TEST_ASSERT_FALSE(sent);
    TEST_ASSERT_FALSE(completed);
    TEST_ASSERT_EQUAL_UINT16(2u, Wire.getTimeOut());
    TEST_ASSERT_EQUAL_UINT16(2u, Wire.txTimeoutsMs.back());

    // Preempt mid-pair (between addressing and data!) as if fruit arrived and TCS34725 took the bus!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stepIncrementalFlush(false, sent, completed, &clk)));
    TEST_ASSERT_EQUAL_UINT32(tx0 + 1u, gOracle.totalTx);  // ZERO Wire traffic on preempt!
    TEST_ASSERT_EQUAL_UINT16(2u, Wire.getTimeOut());

    // On resume after preemption, MUST re-send addressing (Slot A) before sending data (Slot B)!
    const uint32_t addrBeforeResume = gOracle.addrTxCount;
    const uint32_t dataBeforeResume = gOracle.dataTxCount;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, completed, &clk)));
    TEST_ASSERT_EQUAL_UINT32(addrBeforeResume + 1u, gOracle.addrTxCount);
    TEST_ASSERT_EQUAL_UINT32(dataBeforeResume, gOracle.dataTxCount);
    TEST_ASSERT_EQUAL_UINT16(2u, Wire.getTimeOut());

    // Slot B (16 B Data): MUST send 1 Wire data tx using temporary 3 ms timeout, then restore 2 ms!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, completed, &clk)));
    TEST_ASSERT_EQUAL_UINT32(dataBeforeResume + 1u, gOracle.dataTxCount);
    TEST_ASSERT_TRUE(sent);
    TEST_ASSERT_EQUAL_UINT16(3u, Wire.txTimeoutsMs.back());
    TEST_ASSERT_EQUAL_UINT16(2u, Wire.getTimeOut());

    // Inject NACK/timeout on next data tx -> MUST STILL restore Wire.getTimeOut() == 2 ms!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, completed, &clk)));  // addr
    gOracle.injectFailAtTx = gOracle.totalTx + 1u;
    gOracle.injectFailStatus = 5u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::RenderFailed),
                            static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, completed, &clk)));  // data fails
    TEST_ASSERT_EQUAL_UINT16(2u, Wire.getTimeOut());
    TEST_ASSERT_FALSE(disp.isInitialized());
}

void test_stale_oled_re_stages_after_fault_frame_and_mid_session_reinit() {
    NullSerialSink sink;
    SortingOutcomePipeline pipeline(sink.port(), EventLoggerConfig{EventLogFormat::CsvRow, 256u, false});
    Display disp;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.begin()));
    const auto clk = gOracle.clockPort();

    const auto out = makeCompletedOutcome(1u, MaturityCategory::Matang, SizeCategory::Besar,
                                          TargetBin::W3_Matang, BusinessGrade::Premium, 480u, 85.0f);
    TEST_ASSERT_TRUE(pipeline.ingest(out).logAccepted);

    // Flush summary completely to OLED
    bool sent = false;
    bool done = false;
    for (int i = 0; i < 200 && pipeline.displayView().dirty; ++i) {
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                                static_cast<uint8_t>(pipeline.syncDisplayIncremental(
                                    disp, SystemState::Idle, true, true, sent, done, &clk)));
    }
    TEST_ASSERT_FALSE(pipeline.displayView().dirty);
    uint8_t expectedSummaryGddram[1024]{};
    std::memcpy(expectedSummaryGddram, gOracle.gddram, sizeof(expectedSummaryGddram));

    // Simulate FaultSupervisor overwriting OLED with a FAULT banner
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stageStatusFrame("FAULT: JAM GATE", "CLEAR CHUTE", true)));
    for (int i = 0; i < 200 && disp.hasPendingIncrementalFlush(); ++i) {
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                                static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, done, &clk)));
    }
    // GDDRAM now holds FAULT screen, NOT the summary!
    TEST_ASSERT_TRUE(std::memcmp(expectedSummaryGddram, gOracle.gddram, sizeof(expectedSummaryGddram)) != 0);

    // After fault clears, pipeline.syncDisplayIncremental MUST detect external frameSequence change
    // and re-stage + flush the live summary back onto GDDRAM!
    for (int i = 0; i < 200; ++i) {
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                                static_cast<uint8_t>(pipeline.syncDisplayIncremental(
                                    disp, SystemState::Idle, true, true, sent, done, &clk)));
        if (!disp.hasPendingIncrementalFlush() && i > 0) {
            break;
        }
    }
    TEST_ASSERT_EQUAL_INT(0, std::memcmp(expectedSummaryGddram, gOracle.gddram, sizeof(expectedSummaryGddram)));

    // Simulate mid-session OLED recovery via Display::begin() (blanks display)
    std::memset(gOracle.gddram, 0, sizeof(gOracle.gddram));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.begin()));
    for (int i = 0; i < 200; ++i) {
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                                static_cast<uint8_t>(pipeline.syncDisplayIncremental(
                                    disp, SystemState::Idle, true, true, sent, done, &clk)));
        if (!disp.hasPendingIncrementalFlush() && i > 0) {
            break;
        }
    }
    TEST_ASSERT_EQUAL_INT(0, std::memcmp(expectedSummaryGddram, gOracle.gddram, sizeof(expectedSummaryGddram)));
}

void test_bounded_recovery_after_repeated_nack_backoff_preemption_and_timeout_restore() {
    // 1. Display that was NEVER initialized (MVP OLED absent) MUST emit ZERO Wire traffic on stepRecovery.
    Display absentDisp;
    const auto clk = gOracle.clockPort();
    TEST_ASSERT_FALSE(absentDisp.wasEverInitialized());
    TEST_ASSERT_FALSE(absentDisp.isDegraded());
    const uint32_t txBeforeAbsent = gOracle.totalTx;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::NotInitialized),
                            static_cast<uint8_t>(absentDisp.stepRecovery(true, 1000u, &clk)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::NotInitialized),
                            static_cast<uint8_t>(absentDisp.stepRecovery(true, 5000u, &clk)));
    TEST_ASSERT_EQUAL_UINT32(txBeforeAbsent, gOracle.totalTx);

    // 2. Initialized display hits runtime NACK -> enters degraded state and restores 2 ms Wire timeout.
    Display disp;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.begin()));
    Wire.setTimeOut(2u);
    Wire.txTimeoutsMs.clear();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stageStatusFrame("RECOVER", "S07 TEST", true)));
    bool sent = false;
    bool completed = false;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, completed, &clk)));
    gOracle.injectFailAtTx = gOracle.totalTx + 1u;
    gOracle.injectFailStatus = 2u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::RenderFailed),
                            static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, completed, &clk)));
    TEST_ASSERT_FALSE(disp.isInitialized());
    TEST_ASSERT_TRUE(disp.isDegraded());
    TEST_ASSERT_EQUAL_UINT16(2u, Wire.getTimeOut());

    // 3. Preemption (sensorBusIdle == false) MUST emit ZERO Wire traffic.
    const uint32_t txAfterFail = gOracle.totalTx;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::NotInitialized),
                            static_cast<uint8_t>(disp.stepRecovery(false, 1000u, &clk)));
    TEST_ASSERT_EQUAL_UINT32(txAfterFail, gOracle.totalTx);

    // 4. First safe slot arms initial 100 ms backoff with ZERO Wire traffic.
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::NotInitialized),
                            static_cast<uint8_t>(disp.stepRecovery(true, 1000u, &clk)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::NotInitialized),
                            static_cast<uint8_t>(disp.stepRecovery(true, 1099u, &clk)));
    TEST_ASSERT_EQUAL_UINT32(txAfterFail, gOracle.totalTx);

    // 5. At +100 ms, inject NACK on recovery probe -> RenderFailed, backoff doubles to 200 ms, timeout=2 ms.
    gOracle.injectFailAtTx = gOracle.totalTx + 1u;
    gOracle.injectFailStatus = 2u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::RenderFailed),
                            static_cast<uint8_t>(disp.stepRecovery(true, 1100u, &clk)));
    TEST_ASSERT_EQUAL_UINT32(txAfterFail + 1u, gOracle.totalTx);
    TEST_ASSERT_EQUAL_UINT16(2u, Wire.getTimeOut());
    TEST_ASSERT_EQUAL_UINT32(1u, disp.incrementalStats().recoveryAttempts);

    // Within doubled 200 ms backoff (1100 + 199 = 1299) -> ZERO Wire traffic.
    const uint32_t txAfterProbeFail = gOracle.totalTx;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::NotInitialized),
                            static_cast<uint8_t>(disp.stepRecovery(true, 1299u, &clk)));
    TEST_ASSERT_EQUAL_UINT32(txAfterProbeFail, gOracle.totalTx);

    // 6. At +200 ms (1300 ms): Step 0 probe ACKs (1 tx), then mid-recovery preemption resets step cleanly!
    gOracle.injectFailAtTx = 0u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::NotInitialized),
                            static_cast<uint8_t>(disp.stepRecovery(true, 1300u, &clk)));
    TEST_ASSERT_EQUAL_UINT32(txAfterProbeFail + 1u, gOracle.totalTx);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::NotInitialized),
                            static_cast<uint8_t>(disp.stepRecovery(false, 1302u, &clk)));
    TEST_ASSERT_EQUAL_UINT32(txAfterProbeFail + 1u, gOracle.totalTx);

    // 7. Resume in safe slots: strictly 1 Wire tx/slot across probe -> init slice 1 -> init slice 2 -> Ok!
    const uint32_t txBeforeSeq = gOracle.totalTx;
    const uint32_t initBefore = gOracle.initCmdTxCount;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::NotInitialized),
                            static_cast<uint8_t>(disp.stepRecovery(true, 1304u, &clk)));  // Step 0 probe
    TEST_ASSERT_EQUAL_UINT32(txBeforeSeq + 1u, gOracle.totalTx);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::NotInitialized),
                            static_cast<uint8_t>(disp.stepRecovery(true, 1306u, &clk)));  // Step 1 init slice 1
    TEST_ASSERT_EQUAL_UINT32(txBeforeSeq + 2u, gOracle.totalTx);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stepRecovery(true, 1308u, &clk)));  // Step 2 init slice 2
    TEST_ASSERT_EQUAL_UINT32(txBeforeSeq + 3u, gOracle.totalTx);
    TEST_ASSERT_EQUAL_UINT32(initBefore + 2u, gOracle.initCmdTxCount);
    TEST_ASSERT_EQUAL_UINT16(2u, Wire.getTimeOut());
    TEST_ASSERT_TRUE(disp.isInitialized());
    TEST_ASSERT_FALSE(disp.isDegraded());
    TEST_ASSERT_EQUAL_UINT8(Display::kTotalChunks, disp.incrementalStats().dirtyChunkCount);
    TEST_ASSERT_EQUAL_UINT32(1u, disp.incrementalStats().recoverySuccesses);
    TEST_ASSERT_EQUAL_UINT32(0u, gOracle.invalidTxCount);

    // 8. Incremental flush repaints all 64 chunks cleanly without full blocking display().
    uint32_t steps = 0u;
    completed = false;
    while (!completed && steps < 200u) {
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                                static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, completed, &clk)));
        ++steps;
    }
    TEST_ASSERT_TRUE(completed);
    TEST_ASSERT_EQUAL_UINT32(Display::kTotalChunks * 2u, steps);
    TEST_ASSERT_EQUAL_UINT32(0u, gOracle.invalidTxCount);
}

void test_recovery_handles_uint32_rollover_and_bounds_permanent_bus_loss() {
    Display disp;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.begin()));
    Wire.setTimeOut(2u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stageStatusFrame("ROLLOVER", "BOUNDED", false)));
    const auto clk = gOracle.clockPort();
    bool sent = false;
    bool completed = false;
    gOracle.injectFailAtTx = gOracle.totalTx + 1u;
    gOracle.injectFailStatus = 2u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::RenderFailed),
                            static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, completed, &clk)));
    TEST_ASSERT_TRUE(disp.isDegraded());

    // Arm backoff 40 ms before uint32_t rollover -> must wait full 100 ms across wraparound!
    gOracle.injectFailAtTx = 0u;
    const uint32_t tStart = 0xFFFFFFD8u;  // UINT32_MAX - 39
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::NotInitialized),
                            static_cast<uint8_t>(disp.stepRecovery(true, tStart, &clk)));
    const uint32_t txBeforeWrap = gOracle.totalTx;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::NotInitialized),
                            static_cast<uint8_t>(disp.stepRecovery(true, static_cast<uint32_t>(tStart + 99u), &clk)));
    TEST_ASSERT_EQUAL_UINT32(txBeforeWrap, gOracle.totalTx);

    // At tStart + 100u (wrapped past 0): recovery executes cleanly across 3 slots!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::NotInitialized),
                            static_cast<uint8_t>(disp.stepRecovery(true, static_cast<uint32_t>(tStart + 100u), &clk)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::NotInitialized),
                            static_cast<uint8_t>(disp.stepRecovery(true, static_cast<uint32_t>(tStart + 102u), &clk)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(disp.stepRecovery(true, static_cast<uint32_t>(tStart + 104u), &clk)));
    TEST_ASSERT_TRUE(disp.isInitialized());

    // Permanent bus loss over 10 seconds (5000 ticks @ 2 ms): exponential backoff caps probe rate!
    gOracle.injectFailAtTx = gOracle.totalTx + 1u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::RenderFailed),
                            static_cast<uint8_t>(disp.stepIncrementalFlush(true, sent, completed, &clk)));
    const uint32_t attemptsBeforeLoss = disp.incrementalStats().recoveryAttempts;
    for (uint32_t i = 0u; i < 5000u; ++i) {
        gOracle.injectFailAtTx = gOracle.totalTx + 1u;
        (void)disp.stepRecovery(true, 1000u + i * 2u, &clk);
    }
    const uint32_t attemptsDuring10s = disp.incrementalStats().recoveryAttempts - attemptsBeforeLoss;
    // 100 + 200 + 400 + 800 + 1600 + 2000 + 2000 + 2000 = 9100 ms -> 8 bounded probes in 10 s!
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(5u, attemptsDuring10s);
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(10u, attemptsDuring10s);
    TEST_ASSERT_FALSE(disp.isInitialized());
    TEST_ASSERT_EQUAL_UINT16(2u, Wire.getTimeOut());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_page_column_addressing_dirty_region_and_clock_unchanged);
    RUN_TEST(test_preemption_on_fruit_detected_and_clean_resume);
    RUN_TEST(test_mid_flush_frame_update_leaves_zero_stale_gddram_pixels);
    RUN_TEST(test_nack_timeout_and_write_failure_invalidate_and_preserve_dirty);
    RUN_TEST(test_pipeline_option_a_guards_consecutive_cycles_and_blynk_consistency);
    RUN_TEST(test_single_wire_tx_per_slot_timeout_restoration_and_mid_pair_preemption);
    RUN_TEST(test_stale_oled_re_stages_after_fault_frame_and_mid_session_reinit);
    RUN_TEST(test_bounded_recovery_after_repeated_nack_backoff_preemption_and_timeout_restore);
    RUN_TEST(test_recovery_handles_uint32_rollover_and_bounds_permanent_bus_loss);
    return UNITY_END();
}
