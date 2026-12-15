#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "application/OrangeSorter.hpp"
#include "models/SortingRecord.hpp"

namespace orange_sorter::application {

enum class EventLogError : uint8_t {
    Ok = 0,
    InvalidConfig,
    InvalidOutcome,
    InvalidRecord,
    DuplicateCycle,
    BufferTooSmall,
    Busy,
    SinkUnavailable,
    PartialWrite,
    SinkError
};

enum class EventLogFormat : uint8_t {
    CsvRow = 0,
    EventLine
};

// Combines the mandatory PAS SortingRecord snapshot with explicit diagnostic metadata.
// - Absent measurements or angles remain unpopulated (never silently zeroed).
// - timestampIso remains empty until Stage 13 NTP synchronization (mode = UPTIME_MS).
// - servoS2AngleDeg / guideCommandDeg is commanded angle, NOT measured physical angle.
// - targetBin is logical routing target, NOT confirmed physical bin landing.
// - chamberExit is chamber exit confirmation, NOT bin arrival.
struct SortingEventRecord {
    models::SortingRecord record{};
    CycleDisposition disposition = CycleDisposition::Fault;
    CycleReason reason = CycleReason::None;
    std::optional<uint32_t> attemptId{};
    bool hasMeasurement = false;
    bool hasColor = false;
    bool hasSize = false;
    bool hasClassification = false;
    bool hasRoute = false;
    bool hasGuideCommandDeg = false;
    bool openAccepted = false;
    bool commandedOpen = false;
    bool chamberExit = false;
};

struct SerialOutputPort {
    void* context = nullptr;
    bool (*ready)(void*) = nullptr;
    std::size_t (*availableForWrite)(void*) = nullptr;
    std::size_t (*writeBytes)(void*, const uint8_t*, std::size_t) = nullptr;

    bool bound() const { return ready && availableForWrite && writeBytes; }
};

struct EventLoggerConfig {
    EventLogFormat format = EventLogFormat::CsvRow;
    std::size_t maxBytesPerPump = 32u;
    bool emitCsvHeaderFirst = false;
};

inline constexpr const char* kEventCsvHeader =
    "cycle_id,attempt_id,uptime_ms,time_mode,disposition,reason,"
    "r,g,b,c,raw_dist_mm,diameter_mm,diameter_cm,size_cat,maturity_cat,"
    "business_grade,target_bin,servo_s2_cmd_deg,open_accepted,commanded_open,"
    "chamber_exit,profile_id,cal_origin,model_version";

inline constexpr std::size_t kEventCsvColumnCount = 24u;
inline constexpr std::size_t kEventMaxPayloadBytes = 448u;
inline constexpr std::size_t kEventMaxModelVersionLen = 64u;
inline constexpr const char* kEventTimeModeUptime = "UPTIME_MS";

EventLogError mapOutcomeToEventRecord(const CycleOutcome& outcome, SortingEventRecord& outEvent);
EventLogError validateEventRecord(const SortingEventRecord& event);

EventLogError formatCsvHeader(char* outBuffer, std::size_t capacity, std::size_t& outLength);
EventLogError formatCsvRow(const SortingEventRecord& event, char* outBuffer, std::size_t capacity,
                           std::size_t& outLength);
EventLogError formatEventLine(const SortingEventRecord& event, char* outBuffer, std::size_t capacity,
                              std::size_t& outLength);

// Zero-heap, fixed-buffer, non-blocking single-slot event logger.
// Preserves OrangeSorter pending-outcome backpressure without modifying FSM contracts.
// Does NOT provide persistence across reboots or Stage 15 offline cloud buffering.
class SortingEventLogger {
public:
    explicit SortingEventLogger(SerialOutputPort sink, EventLoggerConfig config = {});
    SortingEventLogger(const SortingEventLogger&) = delete;
    SortingEventLogger& operator=(const SortingEventLogger&) = delete;

    // Queue the CSV header row explicitly into the non-blocking transmit buffer.
    EventLogError queueCsvHeader();

    // Validate, format into the internal fixed buffer, and take ownership of one CycleOutcome.
    EventLogError accept(const CycleOutcome& outcome);

    // Bounded non-blocking flush: writes at most min(remaining, availableForWrite, maxBytesPerPump).
    EventLogError pump();

    // Non-blocking bridge to OrangeSorter: never calls sorter.takeOutcome() while a transfer
    // is pending or while the output sink cannot accept bytes, preserving FSM backpressure.
    // Session coupling precondition: if FruitPresenceTracker/OrangeSorter is reconstructed
    // (restarting cycleId at 1), caller must call resetSession() first or pollFrom() will
    // consume the restarted outcome and return EventLogError::DuplicateCycle.
    EventLogError pollFrom(OrangeSorter& sorter);

    // Explicit operator/caller recovery without silent dropping or auto-retry across sessions.
    void discardPending();
    void resetSession();

    bool hasPending() const { return pending_.has_value() || headerPending_; }
    bool hasPendingRecord() const { return pending_.has_value(); }
    bool headerEmitted() const { return headerEmitted_; }
    std::optional<SortingEventRecord> pendingRecord() const { return pending_; }
    std::size_t pendingBytesRemaining() const { return length_ - written_; }
    uint32_t lastAcceptedCycleId() const { return lastAcceptedCycleId_; }
    uint32_t lastCompletedCycleId() const { return lastCompletedCycleId_; }
    uint32_t emittedCount() const { return emittedCount_; }

private:
    EventLogError flushBuffer();

    SerialOutputPort sink_{};
    EventLoggerConfig config_{};
    char payload_[kEventMaxPayloadBytes]{};
    std::size_t length_ = 0;
    std::size_t written_ = 0;
    bool headerEmitted_ = false;
    bool headerPending_ = false;
    bool hasAcceptedCycle_ = false;
    std::optional<SortingEventRecord> pending_{};
    uint32_t lastAcceptedCycleId_ = 0;
    uint32_t lastCompletedCycleId_ = 0;
    uint32_t emittedCount_ = 0;
};

}  // namespace orange_sorter::application
