#include "application/SortingEventLogger.hpp"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <limits>

#include "classification/SortingDecision.hpp"
#include "config/HardwareConfig.hpp"
#include "hardware/SortingActuator.hpp"

namespace orange_sorter::application {
namespace {

using config::HardwareConfig;
using models::BusinessGrade;
using models::CalibrationOrigin;
using models::MaturityCategory;
using models::SizeCategory;
using models::TargetBin;

constexpr uint32_t kHalfU32 = static_cast<uint32_t>(std::numeric_limits<int32_t>::max());
constexpr float kGuideAngleMatchTolDeg = 0.05f;

bool elapsedWithinHalfRange(uint32_t later, uint32_t earlier) {
    return (later - earlier) <= kHalfU32;
}

bool configValid(const EventLoggerConfig& cfg) {
    return (cfg.format == EventLogFormat::CsvRow || cfg.format == EventLogFormat::EventLine) &&
           cfg.maxBytesPerPump > 0u;
}

const char* dispositionToStr(CycleDisposition d) {
    switch (d) {
        case CycleDisposition::Success: return "SUCCESS";
        case CycleDisposition::Rejected: return "REJECTED";
        case CycleDisposition::Fault: return "FAULT";
        default: return nullptr;
    }
}

const char* reasonToStr(CycleReason r) {
    switch (r) {
        case CycleReason::None: return "NONE";
        case CycleReason::StartupOccupied: return "STARTUP_OCCUPIED";
        case CycleReason::Stop: return "STOP";
        case CycleReason::Timing: return "TIMING";
        case CycleReason::Timeout: return "TIMEOUT";
        case CycleReason::Presence: return "PRESENCE";
        case CycleReason::Sensor: return "SENSOR";
        case CycleReason::Classification: return "CLASSIFICATION";
        case CycleReason::Interlock: return "INTERLOCK";
        case CycleReason::Actuator: return "ACTUATOR";
        default: return nullptr;
    }
}

const char* sizeToStr(SizeCategory s) {
    switch (s) {
        case SizeCategory::Unknown: return "UNKNOWN";
        case SizeCategory::Kecil: return "KECIL";
        case SizeCategory::Sedang: return "SEDANG";
        case SizeCategory::Besar: return "BESAR";
        default: return nullptr;
    }
}

const char* maturityToStr(MaturityCategory m) {
    switch (m) {
        case MaturityCategory::Unknown: return "UNKNOWN";
        case MaturityCategory::Mentah: return "MENTAH";
        case MaturityCategory::SetengahMatang: return "SETENGAH_MATANG";
        case MaturityCategory::Matang: return "MATANG";
        default: return nullptr;
    }
}

const char* gradeToStr(BusinessGrade g) {
    switch (g) {
        case BusinessGrade::Unknown: return "UNKNOWN";
        case BusinessGrade::NotApplicable: return "NOT_APPLICABLE";
        case BusinessGrade::Ekonomis: return "EKONOMIS";
        case BusinessGrade::Standar: return "STANDAR";
        case BusinessGrade::Premium: return "PREMIUM";
        default: return nullptr;
    }
}

const char* binToStr(TargetBin b) {
    switch (b) {
        case TargetBin::None: return "NONE";
        case TargetBin::W1_Mentah: return "W1_MENTAH";
        case TargetBin::W2_SetengahMatang: return "W2_SETENGAH_MATANG";
        case TargetBin::W3_Matang: return "W3_MATANG";
        default: return nullptr;
    }
}

const char* originToStr(CalibrationOrigin o) {
    switch (o) {
        case CalibrationOrigin::Unspecified: return "UNSPECIFIED";
        case CalibrationOrigin::Synthetic: return "SYNTHETIC";
        case CalibrationOrigin::Provisional: return "PROVISIONAL";
        case CalibrationOrigin::Physical: return "PHYSICAL";
        default: return nullptr;
    }
}

bool validModelVersion(const char* version) {
    if (!version || version[0] == '\0' || std::strcmp(version, "UNINITIALIZED") == 0) {
        return false;
    }
    std::size_t len = 0;
    for (const char* p = version; *p != '\0'; ++p) {
        const unsigned char uc = static_cast<unsigned char>(*p);
        if (uc < 0x20u || uc > 0x7Eu) {
            return false;
        }
        if (++len > kEventMaxModelVersionLen) {
            return false;
        }
    }
    return len > 0u;
}

bool validGuideAngle(float angleDeg) {
    return std::isfinite(angleDeg) &&
           angleDeg >= HardwareConfig::kServoS2MinMechAngleDeg &&
           angleDeg <= HardwareConfig::kServoS2MaxMechAngleDeg;
}

float normalizeZero(float v) {
    return (v == 0.0f) ? 0.0f : v;
}

float normalizeTenthsZero(float v) {
    return (std::fabs(v) < 0.05f) ? 0.0f : v;
}

struct FixedWriter {
    char* buf = nullptr;
    std::size_t cap = 0;
    std::size_t pos = 0;
    bool overflow = false;

    bool appendChar(char c) {
        if (overflow || !buf || pos + 1u >= cap) {
            overflow = true;
            return false;
        }
        buf[pos++] = c;
        buf[pos] = '\0';
        return true;
    }

    bool appendStr(const char* s) {
        if (!s) {
            return true;
        }
        for (const char* p = s; *p != '\0'; ++p) {
            if (!appendChar(*p)) {
                return false;
            }
        }
        return true;
    }

    bool appendFmt(const char* fmt, ...) {
        if (overflow || !buf || pos + 1u >= cap) {
            overflow = true;
            return false;
        }
        va_list args;
        va_start(args, fmt);
        const int written = std::vsnprintf(buf + pos, cap - pos, fmt, args);
        va_end(args);
        if (written < 0 || static_cast<std::size_t>(written) >= cap - pos) {
            overflow = true;
            return false;
        }
        pos += static_cast<std::size_t>(written);
        return true;
    }

    bool appendCsvEscaped(const char* s) {
        if (!s || s[0] == '\0') {
            return true;
        }
        bool needsQuote = false;
        for (const char* p = s; *p != '\0'; ++p) {
            if (*p == ',' || *p == '"' || *p == '\r' || *p == '\n') {
                needsQuote = true;
                break;
            }
        }
        if (!needsQuote) {
            return appendStr(s);
        }
        if (!appendChar('"')) {
            return false;
        }
        for (const char* p = s; *p != '\0'; ++p) {
            if (*p == '"' && !appendChar('"')) {
                return false;
            }
            if (!appendChar(*p)) {
                return false;
            }
        }
        return appendChar('"');
    }
};

}  // namespace

EventLogError mapOutcomeToEventRecord(const CycleOutcome& outcome, SortingEventRecord& outEvent) {
    outEvent = {};

    // Cross-field outcome contracts that collapse once projected into models::SortingRecord:
    // 1. Labels from a classifier must never smuggle a pre-populated targetBin/businessGrade.
    if (outcome.labels) {
        if (outcome.labels->targetBin != TargetBin::None ||
            outcome.labels->businessGrade != BusinessGrade::Unknown) {
            return EventLogError::InvalidOutcome;
        }
    }
    // 2. Route metadata must match the same attempt's labels modelVersion and measurement provenance.
    if (outcome.route) {
        if (!outcome.labels || !outcome.measurement ||
            !outcome.labels->modelVersion || !outcome.route->modelVersion ||
            std::strcmp(outcome.route->modelVersion, outcome.labels->modelVersion) != 0 ||
            outcome.route->provenance.profileId != outcome.measurement->provenance.profileId ||
            outcome.route->provenance.origin != outcome.measurement->provenance.origin) {
            return EventLogError::InvalidOutcome;
        }
    }

    outEvent.record.sequenceId = outcome.cycleId;
    outEvent.record.uptimeMs = outcome.uptimeMs;
    outEvent.record.timestampIso[0] = '\0';
    outEvent.record.syncedToCloud = false;
    outEvent.record.gateReleased = outcome.commandedOpen && outcome.chamberExit;
    outEvent.disposition = outcome.disposition;
    outEvent.reason = outcome.reason;
    outEvent.attemptId = outcome.attemptId;
    outEvent.openAccepted = outcome.openAccepted;
    outEvent.commandedOpen = outcome.commandedOpen;
    outEvent.chamberExit = outcome.chamberExit;

    if (outcome.measurement) {
        outEvent.hasMeasurement = true;
        outEvent.hasColor = true;
        outEvent.hasSize = true;
        outEvent.record.measurement = *outcome.measurement;
    }
    if (outcome.labels) {
        outEvent.hasClassification = true;
        outEvent.record.classification = *outcome.labels;
    }
    if (outcome.route) {
        outEvent.hasRoute = true;
        outEvent.record.classification.targetBin = outcome.route->targetBin;
        outEvent.record.classification.businessGrade = outcome.route->businessGrade;
    }
    if (outcome.guideCommandDeg) {
        outEvent.hasGuideCommandDeg = true;
        outEvent.record.servoS2AngleDeg = normalizeZero(*outcome.guideCommandDeg);
    } else {
        outEvent.hasGuideCommandDeg = false;
        outEvent.record.servoS2AngleDeg = std::numeric_limits<float>::quiet_NaN();
    }

    // Single source of truth for all record-level invariants.
    if (validateEventRecord(outEvent) != EventLogError::Ok) {
        outEvent = {};
        return EventLogError::InvalidOutcome;
    }
    return EventLogError::Ok;
}

EventLogError validateEventRecord(const SortingEventRecord& event) {
    const auto& rec = event.record;
    if (rec.sequenceId == 0u ||
        !dispositionToStr(event.disposition) ||
        !reasonToStr(event.reason) ||
        rec.timestampIso[0] != '\0' ||
        rec.syncedToCloud ||
        rec.gateReleased != (event.commandedOpen && event.chamberExit)) {
        return EventLogError::InvalidRecord;
    }

    if (event.disposition == CycleDisposition::Success) {
        if (event.reason != CycleReason::None) {
            return EventLogError::InvalidRecord;
        }
    } else if (event.reason == CycleReason::None) {
        return EventLogError::InvalidRecord;
    }

    if (event.attemptId && *event.attemptId == 0u) {
        return EventLogError::InvalidRecord;
    }

    if (event.hasColor != event.hasMeasurement || event.hasSize != event.hasMeasurement) {
        return EventLogError::InvalidRecord;
    }

    if (event.hasMeasurement) {
        if (!event.attemptId || *event.attemptId == 0u) {
            return EventLogError::InvalidRecord;
        }
        const auto& m = rec.measurement;
        if (!m.complete || !m.color.valid || !m.size.valid ||
            m.sequenceId != *event.attemptId ||
            m.provenance.profileId == 0u ||
            m.provenance.origin == CalibrationOrigin::Unspecified ||
            !originToStr(m.provenance.origin)) {
            return EventLogError::InvalidRecord;
        }
        if (!std::isfinite(m.size.rawDistanceMm) ||
            m.size.rawDistanceMm < HardwareConfig::kHcSr04DeadZoneMm ||
            m.size.rawDistanceMm > HardwareConfig::kHcSr04RatedMaxDistanceMm ||
            !std::isfinite(m.size.estimatedDiameterMm) ||
            m.size.estimatedDiameterMm <= 0.0f ||
            m.size.estimatedDiameterMm > HardwareConfig::kHcSr04RatedMaxDistanceMm) {
            return EventLogError::InvalidRecord;
        }
        if (!elapsedWithinHalfRange(rec.uptimeMs, m.color.capturedAtMs) ||
            !elapsedWithinHalfRange(rec.uptimeMs, m.size.capturedAtMs) ||
            !elapsedWithinHalfRange(m.size.capturedAtMs, m.color.capturedAtMs)) {
            return EventLogError::InvalidRecord;
        }
    } else {
        const auto& m = rec.measurement;
        if (m.complete || m.color.valid || m.size.valid || m.sequenceId != 0u ||
            m.provenance.profileId != 0u || m.provenance.origin != CalibrationOrigin::Unspecified) {
            return EventLogError::InvalidRecord;
        }
    }

    if (event.hasClassification) {
        if (!event.hasMeasurement) {
            return EventLogError::InvalidRecord;
        }
        const auto& c = rec.classification;
        if (!c.valid || !maturityToStr(c.maturity) || !sizeToStr(c.size) || !validModelVersion(c.modelVersion)) {
            return EventLogError::InvalidRecord;
        }
        if (event.hasRoute) {
            if (!binToStr(c.targetBin) || !gradeToStr(c.businessGrade)) {
                return EventLogError::InvalidRecord;
            }
            const auto expected = classification::mapSortingDecision(c, rec.measurement.provenance);
            if (c.targetBin != expected.targetBin || c.businessGrade != expected.businessGrade) {
                return EventLogError::InvalidRecord;
            }
        } else if (c.targetBin != TargetBin::None || c.businessGrade != BusinessGrade::Unknown) {
            return EventLogError::InvalidRecord;
        }
    } else if (event.hasRoute || rec.classification.valid ||
               rec.classification.maturity != MaturityCategory::Unknown ||
               rec.classification.size != SizeCategory::Unknown ||
               rec.classification.targetBin != TargetBin::None ||
               rec.classification.businessGrade != BusinessGrade::Unknown) {
        return EventLogError::InvalidRecord;
    }

    if (event.hasGuideCommandDeg) {
        if (!event.hasRoute || rec.classification.targetBin == TargetBin::None ||
            !validGuideAngle(rec.servoS2AngleDeg)) {
            return EventLogError::InvalidRecord;
        }
    } else if (!std::isnan(rec.servoS2AngleDeg)) {
        return EventLogError::InvalidRecord;
    }

    if ((event.commandedOpen || event.chamberExit) && !event.openAccepted) {
        return EventLogError::InvalidRecord;
    }
    if (event.openAccepted &&
        (!event.hasRoute || rec.classification.targetBin == TargetBin::None || !event.hasGuideCommandDeg)) {
        return EventLogError::InvalidRecord;
    }

    if (event.disposition == CycleDisposition::Success) {
        if (!event.attemptId || !event.hasMeasurement || !event.hasClassification ||
            !event.hasRoute || !event.hasGuideCommandDeg ||
            rec.classification.targetBin == TargetBin::None ||
            rec.classification.businessGrade == BusinessGrade::Unknown ||
            !event.openAccepted || !event.commandedOpen || !event.chamberExit || !rec.gateReleased) {
            return EventLogError::InvalidRecord;
        }
        const auto expectedDeg = hardware::SortingActuator::angleForBin(rec.classification.targetBin);
        if (!expectedDeg || std::fabs(rec.servoS2AngleDeg - *expectedDeg) > kGuideAngleMatchTolDeg) {
            return EventLogError::InvalidRecord;
        }
    }

    return EventLogError::Ok;
}

EventLogError formatCsvHeader(char* outBuffer, std::size_t capacity, std::size_t& outLength) {
    outLength = 0u;
    if (!outBuffer || capacity == 0u) {
        return EventLogError::BufferTooSmall;
    }
    outBuffer[0] = '\0';

    FixedWriter w{outBuffer, capacity, 0u, false};
    if (!w.appendStr(kEventCsvHeader) || !w.appendChar('\n')) {
        outBuffer[0] = '\0';
        return EventLogError::BufferTooSmall;
    }
    outLength = w.pos;
    return EventLogError::Ok;
}

EventLogError formatCsvRow(const SortingEventRecord& event, char* outBuffer, std::size_t capacity,
                           std::size_t& outLength) {
    outLength = 0u;
    if (!outBuffer || capacity == 0u) {
        return EventLogError::BufferTooSmall;
    }
    outBuffer[0] = '\0';

    if (validateEventRecord(event) != EventLogError::Ok) {
        return EventLogError::InvalidRecord;
    }

    const auto& rec = event.record;
    FixedWriter w{outBuffer, capacity, 0u, false};

    w.appendFmt("%lu,", static_cast<unsigned long>(rec.sequenceId));
    if (event.attemptId) {
        w.appendFmt("%lu", static_cast<unsigned long>(*event.attemptId));
    }
    w.appendFmt(",%lu,%s,%s,%s,",
                static_cast<unsigned long>(rec.uptimeMs),
                kEventTimeModeUptime,
                dispositionToStr(event.disposition),
                reasonToStr(event.reason));

    if (event.hasColor) {
        const auto& c = rec.measurement.color;
        w.appendFmt("%u,%u,%u,%u,",
                    static_cast<unsigned>(c.red),
                    static_cast<unsigned>(c.green),
                    static_cast<unsigned>(c.blue),
                    static_cast<unsigned>(c.clear));
    } else {
        w.appendStr(",,,,");
    }

    if (event.hasSize) {
        const auto& s = rec.measurement.size;
        w.appendFmt("%.2f,%.2f,%.2f,",
                    static_cast<double>(s.rawDistanceMm),
                    static_cast<double>(s.estimatedDiameterMm),
                    static_cast<double>(s.estimatedDiameterMm / 10.0f));
    } else {
        w.appendStr(",,,");
    }

    if (event.hasClassification) {
        w.appendStr(sizeToStr(rec.classification.size));
        w.appendChar(',');
        w.appendStr(maturityToStr(rec.classification.maturity));
        w.appendChar(',');
    } else {
        w.appendStr(",,");
    }

    if (event.hasRoute) {
        w.appendStr(gradeToStr(rec.classification.businessGrade));
        w.appendChar(',');
        w.appendStr(binToStr(rec.classification.targetBin));
        w.appendChar(',');
    } else {
        w.appendStr(",,");
    }

    if (event.hasGuideCommandDeg) {
        w.appendFmt("%.1f,", static_cast<double>(normalizeTenthsZero(rec.servoS2AngleDeg)));
    } else {
        w.appendChar(',');
    }

    w.appendFmt("%u,%u,%u,",
                event.openAccepted ? 1u : 0u,
                event.commandedOpen ? 1u : 0u,
                event.chamberExit ? 1u : 0u);

    if (event.hasMeasurement) {
        w.appendFmt("%lu,%s,",
                    static_cast<unsigned long>(rec.measurement.provenance.profileId),
                    originToStr(rec.measurement.provenance.origin));
    } else {
        w.appendStr(",,");
    }

    if (event.hasClassification) {
        w.appendCsvEscaped(rec.classification.modelVersion);
    }
    w.appendChar('\n');

    if (w.overflow) {
        outBuffer[0] = '\0';
        outLength = 0u;
        return EventLogError::BufferTooSmall;
    }
    outLength = w.pos;
    return EventLogError::Ok;
}

EventLogError formatEventLine(const SortingEventRecord& event, char* outBuffer, std::size_t capacity,
                              std::size_t& outLength) {
    outLength = 0u;
    if (!outBuffer || capacity == 0u) {
        return EventLogError::BufferTooSmall;
    }
    outBuffer[0] = '\0';

    if (validateEventRecord(event) != EventLogError::Ok) {
        return EventLogError::InvalidRecord;
    }

    const auto& rec = event.record;
    FixedWriter w{outBuffer, capacity, 0u, false};

    w.appendFmt("EVT cycle=%lu attempt=", static_cast<unsigned long>(rec.sequenceId));
    if (event.attemptId) {
        w.appendFmt("%lu", static_cast<unsigned long>(*event.attemptId));
    } else {
        w.appendStr("--");
    }
    w.appendFmt(" t=%lums[%s] disp=%s reason=%s rgb=",
                static_cast<unsigned long>(rec.uptimeMs),
                kEventTimeModeUptime,
                dispositionToStr(event.disposition),
                reasonToStr(event.reason));

    if (event.hasColor) {
        const auto& c = rec.measurement.color;
        w.appendFmt("%u,%u,%u,%u",
                    static_cast<unsigned>(c.red),
                    static_cast<unsigned>(c.green),
                    static_cast<unsigned>(c.blue),
                    static_cast<unsigned>(c.clear));
    } else {
        w.appendStr("--");
    }

    w.appendStr(" d=");
    if (event.hasSize) {
        const auto& s = rec.measurement.size;
        w.appendFmt("%.2fmm(%.2fcm)",
                    static_cast<double>(s.estimatedDiameterMm),
                    static_cast<double>(s.estimatedDiameterMm / 10.0f));
    } else {
        w.appendStr("--");
    }

    w.appendFmt(" size=%s mat=%s grade=%s bin=%s s2_cmd=",
                event.hasClassification ? sizeToStr(rec.classification.size) : "--",
                event.hasClassification ? maturityToStr(rec.classification.maturity) : "--",
                event.hasRoute ? gradeToStr(rec.classification.businessGrade) : "--",
                event.hasRoute ? binToStr(rec.classification.targetBin) : "--");

    if (event.hasGuideCommandDeg) {
        w.appendFmt("%.1fdeg", static_cast<double>(normalizeTenthsZero(rec.servoS2AngleDeg)));
    } else {
        w.appendStr("--deg");
    }

    w.appendFmt(" gate=%u,%u,%u cal=",
                event.openAccepted ? 1u : 0u,
                event.commandedOpen ? 1u : 0u,
                event.chamberExit ? 1u : 0u);

    if (event.hasMeasurement) {
        w.appendFmt("%lu:%s",
                    static_cast<unsigned long>(rec.measurement.provenance.profileId),
                    originToStr(rec.measurement.provenance.origin));
    } else {
        w.appendStr("--:--");
    }

    w.appendStr(" model=");
    w.appendStr(event.hasClassification ? rec.classification.modelVersion : "--");
    w.appendChar('\n');

    if (w.overflow) {
        outBuffer[0] = '\0';
        outLength = 0u;
        return EventLogError::BufferTooSmall;
    }
    outLength = w.pos;
    return EventLogError::Ok;
}

SortingEventLogger::SortingEventLogger(SerialOutputPort sink, EventLoggerConfig config)
    : sink_(sink), config_(config) {}

EventLogError SortingEventLogger::queueCsvHeader() {
    if (!configValid(config_) || config_.format != EventLogFormat::CsvRow) {
        return EventLogError::InvalidConfig;
    }
    if (hasPending()) {
        return EventLogError::Busy;
    }
    std::size_t formattedLen = 0u;
    const auto err = formatCsvHeader(payload_, sizeof(payload_), formattedLen);
    if (err != EventLogError::Ok) {
        return err;
    }
    length_ = formattedLen;
    written_ = 0u;
    headerPending_ = true;
    return EventLogError::Ok;
}

EventLogError SortingEventLogger::accept(const CycleOutcome& outcome) {
    if (!configValid(config_)) {
        return EventLogError::InvalidConfig;
    }
    if (hasPending()) {
        return EventLogError::Busy;
    }

    SortingEventRecord event{};
    const auto mapped = mapOutcomeToEventRecord(outcome, event);
    if (mapped != EventLogError::Ok) {
        return mapped;
    }

    if (hasAcceptedCycle_) {
        const uint32_t delta = outcome.cycleId - lastAcceptedCycleId_;
        if (delta == 0u || delta > kHalfU32) {
            return EventLogError::DuplicateCycle;
        }
    }

    std::size_t formattedLen = 0u;
    const auto formatted = (config_.format == EventLogFormat::CsvRow)
        ? formatCsvRow(event, payload_, sizeof(payload_), formattedLen)
        : formatEventLine(event, payload_, sizeof(payload_), formattedLen);
    if (formatted != EventLogError::Ok) {
        length_ = 0u;
        written_ = 0u;
        return formatted;
    }

    pending_ = event;
    length_ = formattedLen;
    written_ = 0u;
    hasAcceptedCycle_ = true;
    lastAcceptedCycleId_ = outcome.cycleId;
    return EventLogError::Ok;
}

EventLogError SortingEventLogger::flushBuffer() {
    if (!configValid(config_)) {
        return EventLogError::InvalidConfig;
    }
    if (!hasPending()) {
        return EventLogError::Ok;
    }
    if (!sink_.bound() || !sink_.ready(sink_.context)) {
        return EventLogError::SinkUnavailable;
    }
    const std::size_t avail = sink_.availableForWrite(sink_.context);
    if (avail == 0u) {
        return EventLogError::PartialWrite;
    }

    const std::size_t remaining = length_ - written_;
    std::size_t chunk = remaining < avail ? remaining : avail;
    if (chunk > config_.maxBytesPerPump) {
        chunk = config_.maxBytesPerPump;
    }

    const std::size_t wrote = sink_.writeBytes(
        sink_.context,
        reinterpret_cast<const uint8_t*>(payload_ + written_),
        chunk);
    if (wrote == 0u || wrote > chunk) {
        return EventLogError::SinkError;
    }

    written_ += wrote;
    if (written_ < length_) {
        return EventLogError::PartialWrite;
    }

    if (headerPending_) {
        headerPending_ = false;
        headerEmitted_ = true;
    } else if (pending_) {
        lastCompletedCycleId_ = pending_->record.sequenceId;
        ++emittedCount_;
        pending_.reset();
    }
    length_ = 0u;
    written_ = 0u;
    payload_[0] = '\0';
    return EventLogError::Ok;
}

EventLogError SortingEventLogger::pump() {
    return flushBuffer();
}

EventLogError SortingEventLogger::pollFrom(OrangeSorter& sorter) {
    if (!configValid(config_)) {
        return EventLogError::InvalidConfig;
    }
    if (hasPending()) {
        return flushBuffer();
    }
    if (!sink_.bound() || !sink_.ready(sink_.context)) {
        return EventLogError::SinkUnavailable;
    }
    if (sink_.availableForWrite(sink_.context) == 0u) {
        return EventLogError::PartialWrite;
    }
    if (config_.emitCsvHeaderFirst && config_.format == EventLogFormat::CsvRow && !headerEmitted_) {
        const auto q = queueCsvHeader();
        if (q != EventLogError::Ok) {
            return q;
        }
        return flushBuffer();
    }

    const auto outcome = sorter.takeOutcome();
    if (!outcome) {
        return EventLogError::Ok;
    }
    const auto acc = accept(*outcome);
    if (acc != EventLogError::Ok) {
        return acc;
    }
    return flushBuffer();
}

void SortingEventLogger::discardPending() {
    pending_.reset();
    headerPending_ = false;
    length_ = 0u;
    written_ = 0u;
    payload_[0] = '\0';
}

void SortingEventLogger::resetSession() {
    discardPending();
    headerEmitted_ = false;
    hasAcceptedCycle_ = false;
    lastAcceptedCycleId_ = 0u;
    lastCompletedCycleId_ = 0u;
    emittedCount_ = 0u;
}

}  // namespace orange_sorter::application
