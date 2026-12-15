#include "cloud/CloudClient.hpp"

#include <cmath>
#include <cstring>
#include <limits>

namespace orange_sorter::cloud {
namespace {

constexpr uint32_t kHalfU32 = static_cast<uint32_t>(std::numeric_limits<int32_t>::max());
constexpr uint8_t kStatusSyncPinCount = 5u;

bool isAsciiDigit(char ch) {
    return ch >= '0' && ch <= '9';
}

bool isPrintableAscii(const char* s, std::size_t minLen, std::size_t maxLen) {
    if (!s) {
        return minLen == 0u;
    }
    std::size_t len = 0u;
    for (const char* p = s; *p != '\0'; ++p) {
        const unsigned char uc = static_cast<unsigned char>(*p);
        if (uc < 0x20u || uc > 0x7Eu) {
            return false;
        }
        if (++len > maxLen) {
            return false;
        }
    }
    return len >= minLen;
}

bool isValidTokenAscii(const char* s, std::size_t minLen, std::size_t maxLen) {
    if (!s) {
        return minLen == 0u;
    }
    std::size_t len = 0u;
    for (const char* p = s; *p != '\0'; ++p) {
        const unsigned char uc = static_cast<unsigned char>(*p);
        if (uc <= 0x20u || uc > 0x7Eu) {
            return false;
        }
        if (++len > maxLen) {
            return false;
        }
    }
    return len >= minLen;
}

// Bounded check for "YYYY-MM-DD HH:MM:SS" (never calls unbounded std::strlen on untrusted buffers).
bool isValidLocalIsoTimestamp(const char (&buf)[24]) {
    if (buf[19] != '\0') {
        return false;
    }
    for (std::size_t i = 0u; i < 19u; ++i) {
        if (i == 4u || i == 7u) {
            if (buf[i] != '-') return false;
        } else if (i == 10u) {
            if (buf[i] != ' ') return false;
        } else if (i == 13u || i == 16u) {
            if (buf[i] != ':') return false;
        } else {
            if (!isAsciiDigit(buf[i])) return false;
        }
    }
    return true;
}

bool validateTimestampProvenance(const StampedEventRecord& stamped) {
    if (stamped.timestamp.eventUptimeMs != stamped.stage11Event.record.uptimeMs) {
        return false;
    }
    if (stamped.timestamp.source == TimestampSource::UptimeOnly) {
        return stamped.timestamp.utcEpochSec == 0 &&
               stamped.timestamp.utcIso8601[0] == '\0' &&
               stamped.timestamp.localIso[0] == '\0';
    }
    if (stamped.timestamp.source == TimestampSource::WallClockUtcSynced ||
        stamped.timestamp.source == TimestampSource::WallClockHoldover) {
        return isValidEpochUtcSec(stamped.timestamp.utcEpochSec) &&
               isValidLocalIsoTimestamp(stamped.timestamp.localIso);
    }
    return false;
}

void copyBoundedString(char* dst, std::size_t dstSize, const char* src) {
    if (dstSize == 0u) {
        return;
    }
    if (!src) {
        dst[0] = '\0';
        return;
    }
    std::size_t i = 0u;
    while (i + 1u < dstSize && src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

uint32_t computeExponentialBackoffMs(uint32_t initialMs, uint32_t maxMs, uint32_t consecutiveFailures) {
    if (consecutiveFailures == 0u) {
        return 0u;
    }
    const uint32_t shift = (consecutiveFailures - 1u) > 16u ? 16u : (consecutiveFailures - 1u);
    const uint64_t raw = static_cast<uint64_t>(initialMs) << shift;
    return raw > static_cast<uint64_t>(maxMs) ? maxMs : static_cast<uint32_t>(raw);
}

uint32_t nextNonZeroId(uint32_t& counter) {
    uint32_t id = counter++;
    if (id == 0u) {
        id = counter++;
    }
    return id;
}

bool isValidSystemState(application::SystemState state) {
    return static_cast<uint8_t>(state) <= static_cast<uint8_t>(application::SystemState::Hold);
}

bool isValidCountersForBlynk(const hardware::SortingCountersSnapshot& c) {
    const uint32_t kMaxI32 = static_cast<uint32_t>(std::numeric_limits<int32_t>::max());
    return c.mentahCount <= kMaxI32 &&
           c.setengahMatangCount <= kMaxI32 &&
           c.matangCount <= kMaxI32;
}

bool isValidBlynkDiameterMm(float mm) {
    return std::isfinite(mm) && mm > 0.0f && mm <= kMaxBlynkDiameterMm;
}

int32_t computeReadyIndicator(const SystemLiveStatus& liveStatus, bool remotePaused) {
    return (liveStatus.sorterState == application::SystemState::Idle &&
            liveStatus.safetyGates.allowsAutoSorting() &&
            !remotePaused)
        ? 1
        : 0;
}

void initPinWriteInt(BlynkPinWrite& item, uint8_t vpin, int32_t val) {
    item.vpin = vpin;
    item.kind = BlynkValueKind::Int32;
    item.intValue = val;
    item.doubleValue = 0.0;
    item.stringValue[0] = '\0';
}

void initPinWriteDouble(BlynkPinWrite& item, uint8_t vpin, double val) {
    item.vpin = vpin;
    item.kind = BlynkValueKind::Double;
    item.intValue = 0;
    item.doubleValue = val;
    item.stringValue[0] = '\0';
}

bool initPinWriteString(BlynkPinWrite& item, uint8_t vpin, const char* text) {
    if (!text) {
        return false;
    }
    const std::size_t len = std::strlen(text);
    if (len > kMaxBlynkStringPayloadLen) {
        return false;
    }
    item.vpin = vpin;
    item.kind = BlynkValueKind::String;
    item.intValue = 0;
    item.doubleValue = 0.0;
    std::memcpy(item.stringValue, text, len + 1u);
    return true;
}

void clearBatch(BlynkWriteBatch& batch) {
    batch.count = 0u;
    for (auto& item : batch.items) {
        initPinWriteInt(item, 0u, 0);
    }
}

bool appendIntWrite(BlynkWriteBatch& batch, uint8_t vpin, int32_t val) {
    if (batch.count >= kMaxBlynkBatchWrites) {
        return false;
    }
    initPinWriteInt(batch.items[batch.count++], vpin, val);
    return true;
}

bool appendDoubleWrite(BlynkWriteBatch& batch, uint8_t vpin, double val) {
    if (batch.count >= kMaxBlynkBatchWrites || !std::isfinite(val)) {
        return false;
    }
    initPinWriteDouble(batch.items[batch.count++], vpin, val);
    return true;
}

bool appendStringWrite(BlynkWriteBatch& batch, uint8_t vpin, const char* text) {
    if (batch.count >= kMaxBlynkBatchWrites) {
        return false;
    }
    if (!initPinWriteString(batch.items[batch.count], vpin, text)) {
        return false;
    }
    ++batch.count;
    return true;
}

bool buildStatusSyncPin(uint8_t idx,
                        const hardware::SortingCountersSnapshot& counters,
                        const SystemLiveStatus& liveStatus,
                        bool remotePaused,
                        BlynkPinWrite& outPin) {
    if (!isValidSystemState(liveStatus.sorterState) || !isValidCountersForBlynk(counters)) {
        return false;
    }
    switch (idx) {
        case 0u: {
            const char* text = systemStateToBlynkStatusText(liveStatus.sorterState);
            return text[0] != '\0' && initPinWriteString(outPin, config::BlynkPins::kSystemStatus, text);
        }
        case 1u:
            initPinWriteInt(outPin, config::BlynkPins::kSystemReadyIndicator,
                            computeReadyIndicator(liveStatus, remotePaused));
            return true;
        case 2u:
            initPinWriteInt(outPin, config::BlynkPins::kMentahCounter,
                            static_cast<int32_t>(counters.mentahCount));
            return true;
        case 3u:
            initPinWriteInt(outPin, config::BlynkPins::kSetengahMatangCounter,
                            static_cast<int32_t>(counters.setengahMatangCount));
            return true;
        case 4u:
            initPinWriteInt(outPin, config::BlynkPins::kMatangCounter,
                            static_cast<int32_t>(counters.matangCount));
            return true;
        default:
            return false;
    }
}

void refreshLivePinIfNeeded(BlynkPinWrite& pin,
                            const SystemLiveStatus& liveStatus,
                            bool remotePaused,
                            bool hasLatestCounters,
                            const hardware::SortingCountersSnapshot& latestCounters) {
    if (pin.vpin == config::BlynkPins::kSystemStatus && isValidSystemState(liveStatus.sorterState)) {
        const char* text = systemStateToBlynkStatusText(liveStatus.sorterState);
        if (text[0] != '\0') {
            initPinWriteString(pin, config::BlynkPins::kSystemStatus, text);
        }
    } else if (pin.vpin == config::BlynkPins::kSystemReadyIndicator) {
        initPinWriteInt(pin, config::BlynkPins::kSystemReadyIndicator,
                        computeReadyIndicator(liveStatus, remotePaused));
    } else if (hasLatestCounters && isValidCountersForBlynk(latestCounters)) {
        if (pin.vpin == config::BlynkPins::kMentahCounter) {
            initPinWriteInt(pin, config::BlynkPins::kMentahCounter,
                            static_cast<int32_t>(latestCounters.mentahCount));
        } else if (pin.vpin == config::BlynkPins::kSetengahMatangCounter) {
            initPinWriteInt(pin, config::BlynkPins::kSetengahMatangCounter,
                            static_cast<int32_t>(latestCounters.setengahMatangCount));
        } else if (pin.vpin == config::BlynkPins::kMatangCounter) {
            initPinWriteInt(pin, config::BlynkPins::kMatangCounter,
                            static_cast<int32_t>(latestCounters.matangCount));
        }
    }
}

struct FixedWriter {
    char* buf = nullptr;
    std::size_t cap = 0u;
    std::size_t pos = 0u;
    bool overflow = false;

    void appendChar(char ch) {
        if (overflow || !buf || pos + 1u >= cap) {
            overflow = true;
            return;
        }
        buf[pos++] = ch;
        buf[pos] = '\0';
    }

    void appendStr(const char* s) {
        if (!s) {
            return;
        }
        for (const char* p = s; *p != '\0'; ++p) {
            appendChar(*p);
        }
    }

    void appendU32(uint32_t v) {
        char tmp[12];
        std::size_t n = 0u;
        do {
            tmp[n++] = static_cast<char>('0' + (v % 10u));
            v /= 10u;
        } while (v != 0u);
        while (n > 0u) {
            appendChar(tmp[--n]);
        }
    }

    void appendTenths(double v, bool explicitPlus) {
        if (!std::isfinite(v)) {
            overflow = true;
            return;
        }
        int64_t tenths = static_cast<int64_t>(v >= 0.0 ? (v * 10.0 + 0.5) : (v * 10.0 - 0.5));
        if (tenths < 0) {
            appendChar('-');
            tenths = -tenths;
        } else if (explicitPlus && tenths > 0) {
            appendChar('+');
        }
        appendU32(static_cast<uint32_t>(tenths / 10));
        appendChar('.');
        appendChar(static_cast<char>('0' + (tenths % 10)));
    }
};

const char* shortMaturityCode(models::MaturityCategory m) {
    switch (m) {
        case models::MaturityCategory::Mentah: return "MNT";
        case models::MaturityCategory::SetengahMatang: return "STM";
        case models::MaturityCategory::Matang: return "MAT";
        case models::MaturityCategory::Unknown:
        default: return "UNK";
    }
}

const char* shortSizeCode(models::SizeCategory s) {
    switch (s) {
        case models::SizeCategory::Kecil: return "KCL";
        case models::SizeCategory::Sedang: return "SDG";
        case models::SizeCategory::Besar: return "BSR";
        case models::SizeCategory::Unknown:
        default: return "UNK";
    }
}

const char* shortGradeCode(models::BusinessGrade g) {
    switch (g) {
        case models::BusinessGrade::Ekonomis: return "EKO";
        case models::BusinessGrade::Standar: return "STD";
        case models::BusinessGrade::Premium: return "PRM";
        case models::BusinessGrade::NotApplicable:
        case models::BusinessGrade::Unknown:
        default: return "NA";
    }
}

const char* shortBinCode(models::TargetBin b) {
    switch (b) {
        case models::TargetBin::W1_Mentah: return "W1";
        case models::TargetBin::W2_SetengahMatang: return "W2";
        case models::TargetBin::W3_Matang: return "W3";
        case models::TargetBin::None:
        default: return "";
    }
}

const char* shortReasonCode(application::CycleReason r) {
    switch (r) {
        case application::CycleReason::None: return "NON";
        case application::CycleReason::StartupOccupied: return "OCC";
        case application::CycleReason::Stop: return "STP";
        case application::CycleReason::Timing: return "TMG";
        case application::CycleReason::Timeout: return "TMO";
        case application::CycleReason::Presence: return "PRS";
        case application::CycleReason::Sensor: return "SNS";
        case application::CycleReason::Classification: return "CLS";
        case application::CycleReason::Interlock: return "ILK";
        case application::CycleReason::Actuator: return "ACT";
        default: return "UNK";
    }
}

}  // namespace

bool validateCloudClientConfig(const CloudClientConfig& config) {
    if (!isValidTokenAscii(config.credentials.templateId, 1u, kMaxBlynkTemplateIdLen) ||
        std::strcmp(config.credentials.templateId, "TMPL_REPLACE_ME") == 0) {
        return false;
    }
    if (!isPrintableAscii(config.credentials.templateName, 1u, kMaxBlynkTemplateNameLen)) {
        return false;
    }
    if (!isValidTokenAscii(config.credentials.authToken, 1u, kMaxBlynkAuthTokenLen) ||
        std::strcmp(config.credentials.authToken, "REPLACE_WITH_BLYNK_AUTH_TOKEN") == 0) {
        return false;
    }

    if (!isValidTokenAscii(config.server.host, 1u, kMaxBlynkHostLen) || config.server.port == 0u) {
        return false;
    }

    const auto& p = config.policy;
    if (p.connectTimeoutMs == 0u || p.connectTimeoutMs > kHalfU32 ||
        p.initialBackoffMs == 0u || p.initialBackoffMs > kHalfU32 ||
        p.maxBackoffMs < p.initialBackoffMs || p.maxBackoffMs > kHalfU32 ||
        p.minWriteIntervalMs < kMinBlynkWriteIntervalMs || p.minWriteIntervalMs > kHalfU32 ||
        p.maxWritesPerTick != 1u ||
        p.maxTickDurationUs == 0u || p.maxTickDurationUs > config::SystemConfig::kHealthyTickUs) {
        return false;
    }

    return true;
}

const char* systemStateToBlynkStatusText(application::SystemState state) {
    switch (state) {
        case application::SystemState::Uninitialized:
            return "UNINIT";
        case application::SystemState::Idle:
            return "READY";
        case application::SystemState::FruitDetected:
        case application::SystemState::Measuring:
        case application::SystemState::Classifying:
            return "MEASURING";
        case application::SystemState::PositioningGuide:
        case application::SystemState::GuideSettling:
        case application::SystemState::ReleasingFruit:
        case application::SystemState::WaitingSettle:
        case application::SystemState::ClosingGate:
        case application::SystemState::WaitingClearance:
        case application::SystemState::ReturningGuide:
        case application::SystemState::LoggingAndReset:
            return "SORTING";
        case application::SystemState::Hold:
            return "HOLD";
        case application::SystemState::Fault:
            return "FAULT";
        default:
            return "";
    }
}

const char* sizeCategoryToBlynkText(models::SizeCategory size) {
    switch (size) {
        case models::SizeCategory::Kecil: return "Kecil";
        case models::SizeCategory::Sedang: return "Sedang";
        case models::SizeCategory::Besar: return "Besar";
        case models::SizeCategory::Unknown:
        default: return "Unknown";
    }
}

const char* businessGradeToBlynkText(models::BusinessGrade grade) {
    switch (grade) {
        case models::BusinessGrade::Ekonomis: return "Ekonomis";
        case models::BusinessGrade::Standar: return "Standar";
        case models::BusinessGrade::Premium: return "Premium";
        case models::BusinessGrade::NotApplicable:
        case models::BusinessGrade::Unknown:
        default: return "N/A";
    }
}

bool formatBlynkServoStatus(const application::SortingEventRecord& event,
                            char (&outBuf)[kMaxBlynkStringPayloadLen + 1u]) {
    outBuf[0] = '\0';
    FixedWriter w{outBuf, sizeof(outBuf), 0u, false};
    // Explicit "CMD " prefix + past-tense "OPENED"/"CLOSED": commanded release & target bin,
    // NOT measured physical position or physical bin landing confirmation.
    w.appendStr("CMD S1:");
    w.appendStr(event.commandedOpen ? "OPENED" : "CLOSED");
    w.appendStr(" S2:");
    if (event.hasGuideCommandDeg) {
        const float deg = event.record.servoS2AngleDeg;
        if (!std::isfinite(deg) || deg < -180.0f || deg > 180.0f) {
            outBuf[0] = '\0';
            return false;
        }
        w.appendTenths(static_cast<double>(deg), true);
        w.appendChar('d');
    } else {
        w.appendStr("NA");
    }
    if (event.hasRoute && event.record.classification.targetBin != models::TargetBin::None) {
        w.appendStr("->");
        w.appendStr(shortBinCode(event.record.classification.targetBin));
    }
    if (w.overflow) {
        outBuf[0] = '\0';
        return false;
    }
    return true;
}

bool formatBlynkEventLogLine(const StampedEventRecord& stamped,
                             char (&outBuf)[kMaxBlynkStringPayloadLen + 1u]) {
    outBuf[0] = '\0';
    const auto& ev = stamped.stage11Event;
    if (application::validateEventRecord(ev) != application::EventLogError::Ok ||
        !validateTimestampProvenance(stamped)) {
        return false;
    }

    FixedWriter w{outBuf, sizeof(outBuf), 0u, false};

    w.appendChar('#');
    w.appendU32(ev.record.sequenceId);
    w.appendChar(' ');

    if (stamped.timestamp.source == TimestampSource::UptimeOnly) {
        w.appendStr("UP:");
        w.appendU32(ev.record.uptimeMs);
        w.appendStr("ms");
    } else {
        w.appendStr(stamped.timestamp.localIso);
    }

    w.appendChar(' ');
    if (ev.disposition == application::CycleDisposition::Success) {
        w.appendStr("OK");
    } else if (ev.disposition == application::CycleDisposition::Rejected) {
        w.appendStr("REJ:");
        w.appendStr(shortReasonCode(ev.reason));
    } else {
        w.appendStr("FLT:");
        w.appendStr(shortReasonCode(ev.reason));
    }

    w.appendChar(' ');
    const auto mat = ev.hasClassification ? ev.record.classification.maturity : models::MaturityCategory::Unknown;
    const auto sz = ev.hasClassification ? ev.record.classification.size : models::SizeCategory::Unknown;
    const auto gr = ev.hasClassification ? ev.record.classification.businessGrade : models::BusinessGrade::Unknown;
    w.appendStr(shortMaturityCode(mat));
    w.appendChar('/');
    w.appendStr(shortSizeCode(sz));
    w.appendChar('/');
    w.appendStr(shortGradeCode(gr));

    w.appendStr(" D:");
    if (ev.hasSize && ev.record.measurement.size.valid) {
        const float mm = ev.record.measurement.size.estimatedDiameterMm;
        if (!isValidBlynkDiameterMm(mm)) {
            outBuf[0] = '\0';
            return false;
        }
        w.appendTenths(static_cast<double>(mm) / 10.0, false);
        w.appendStr("cm");
    } else {
        w.appendStr("NA");
    }

    w.appendStr(" RGB:");
    if (ev.hasColor && ev.record.measurement.color.valid) {
        w.appendU32(ev.record.measurement.color.red);
        w.appendChar(',');
        w.appendU32(ev.record.measurement.color.green);
        w.appendChar(',');
        w.appendU32(ev.record.measurement.color.blue);
    } else {
        w.appendStr("NA");
    }

    w.appendStr(" S2:");
    if (ev.hasGuideCommandDeg) {
        const float deg = ev.record.servoS2AngleDeg;
        if (!std::isfinite(deg) || deg < -180.0f || deg > 180.0f) {
            outBuf[0] = '\0';
            return false;
        }
        w.appendTenths(static_cast<double>(deg), true);
        w.appendChar('d');
    } else {
        w.appendStr("NA");
    }
    if (ev.hasRoute && ev.record.classification.targetBin != models::TargetBin::None) {
        w.appendStr("->");
        w.appendStr(shortBinCode(ev.record.classification.targetBin));
    }

    w.appendStr(" EX:");
    w.appendChar(ev.chamberExit ? '1' : '0');

    if (w.overflow) {
        outBuf[0] = '\0';
        return false;
    }
    return true;
}

CloudError buildStatusSyncBatch(const hardware::SortingCountersSnapshot& counters,
                                const SystemLiveStatus& liveStatus,
                                bool remotePaused,
                                BlynkWriteBatch& outBatch) {
    clearBatch(outBatch);
    for (uint8_t i = 0u; i < kStatusSyncPinCount; ++i) {
        if (!buildStatusSyncPin(i, counters, liveStatus, remotePaused, outBatch.items[i])) {
            clearBatch(outBatch);
            return CloudError::InvalidPayload;
        }
    }
    outBatch.count = kStatusSyncPinCount;
    return CloudError::Ok;
}

CloudError buildEventTelemetryBatch(const StampedEventRecord& stamped,
                                    const hardware::SortingCountersSnapshot& counters,
                                    const SystemLiveStatus& liveStatus,
                                    bool remotePaused,
                                    BlynkWriteBatch& outBatch) {
    clearBatch(outBatch);
    const auto& ev = stamped.stage11Event;
    if (application::validateEventRecord(ev) != application::EventLogError::Ok ||
        !validateTimestampProvenance(stamped) ||
        !isValidSystemState(liveStatus.sorterState) ||
        !isValidCountersForBlynk(counters)) {
        return CloudError::InvalidPayload;
    }

    if (ev.hasColor) {
        if (!ev.record.measurement.color.valid) {
            return CloudError::InvalidPayload;
        }
        if (!appendIntWrite(outBatch, config::BlynkPins::kRed, static_cast<int32_t>(ev.record.measurement.color.red)) ||
            !appendIntWrite(outBatch, config::BlynkPins::kGreen, static_cast<int32_t>(ev.record.measurement.color.green)) ||
            !appendIntWrite(outBatch, config::BlynkPins::kBlue, static_cast<int32_t>(ev.record.measurement.color.blue))) {
            clearBatch(outBatch);
            return CloudError::InvalidPayload;
        }
    }

    if (ev.hasSize) {
        const float mm = ev.record.measurement.size.estimatedDiameterMm;
        if (!ev.record.measurement.size.valid || !isValidBlynkDiameterMm(mm)) {
            clearBatch(outBatch);
            return CloudError::InvalidPayload;
        }
        const double diameterCm = static_cast<double>(mm) / 10.0;
        if (!appendDoubleWrite(outBatch, config::BlynkPins::kDiameterCm, diameterCm)) {
            clearBatch(outBatch);
            return CloudError::InvalidPayload;
        }
    }

    const auto mat = ev.hasClassification ? ev.record.classification.maturity : models::MaturityCategory::Unknown;
    const auto sz = ev.hasClassification ? ev.record.classification.size : models::SizeCategory::Unknown;
    const auto gr = ev.hasClassification ? ev.record.classification.businessGrade : models::BusinessGrade::Unknown;

    char servoText[kMaxBlynkStringPayloadLen + 1u]{};
    char logLine[kMaxBlynkStringPayloadLen + 1u]{};
    if (!formatBlynkServoStatus(ev, servoText) || !formatBlynkEventLogLine(stamped, logLine)) {
        clearBatch(outBatch);
        return CloudError::InvalidPayload;
    }

    const int32_t readyLed = computeReadyIndicator(liveStatus, remotePaused);

    // Order V11 (Event Log) strictly LAST so partial mid-batch failure never duplicates Terminal lines.
    if (!appendIntWrite(outBatch, config::BlynkPins::kMaturityCategoryId, static_cast<int32_t>(mat)) ||
        !appendStringWrite(outBatch, config::BlynkPins::kSizeCategory, sizeCategoryToBlynkText(sz)) ||
        !appendStringWrite(outBatch, config::BlynkPins::kBusinessGrade, businessGradeToBlynkText(gr)) ||
        !appendIntWrite(outBatch, config::BlynkPins::kMentahCounter, static_cast<int32_t>(counters.mentahCount)) ||
        !appendIntWrite(outBatch, config::BlynkPins::kSetengahMatangCounter, static_cast<int32_t>(counters.setengahMatangCount)) ||
        !appendIntWrite(outBatch, config::BlynkPins::kMatangCounter, static_cast<int32_t>(counters.matangCount)) ||
        !appendStringWrite(outBatch, config::BlynkPins::kSystemStatus, systemStateToBlynkStatusText(liveStatus.sorterState)) ||
        !appendIntWrite(outBatch, config::BlynkPins::kSystemReadyIndicator, readyLed) ||
        !appendStringWrite(outBatch, config::BlynkPins::kServoStatus, servoText) ||
        !appendStringWrite(outBatch, config::BlynkPins::kEventLog, logLine)) {
        clearBatch(outBatch);
        return CloudError::InvalidPayload;
    }

    return CloudError::Ok;
}

CloudClient::CloudClient(MonotonicClockPort clock, BlynkTransportPort transport)
    : clock_(clock), transport_(transport) {}

void CloudClient::reset() {
    if (initialized_ && transport_.bound()) {
        if (pendingAbort_) {
            transport_.abortConnect(transport_.context, pendingAbortAttemptId_);
            pendingAbort_ = false;
            pendingAbortAttemptId_ = 0u;
        } else if (status_.blynkState == BlynkConnectionState::Connecting ||
                   status_.blynkState == BlynkConnectionState::Connected) {
            transport_.abortConnect(transport_.context, status_.currentAttemptId);
        }
    }
    std::memset(templateIdBuf_, 0, sizeof(templateIdBuf_));
    std::memset(templateNameBuf_, 0, sizeof(templateNameBuf_));
    std::memset(authTokenBuf_, 0, sizeof(authTokenBuf_));
    std::memset(hostBuf_, 0, sizeof(hostBuf_));
    config_ = {};
    status_ = {};
    initialized_ = false;
    autoConnectEnabled_ = false;
    remotePaused_ = false;
    hasAcceptedCycle_ = false;
    hasSubmittedCycle_ = false;
    hasAcceptedCommandSeq_ = false;
    lastAcceptedCommandSeq_ = 0u;
    lastObservedSnapshotVersion_ = 0u;
    lastSampledMs_ = 0u;
    monotonicAccumMs_ = 0u;
    nextAttemptId_ = 1u;
    nextSessionId_ = 1u;
    attemptStartedAccumMs_ = 0u;
    backoffStartedAccumMs_ = 0u;
    pendingAbort_ = false;
    pendingAbortAttemptId_ = 0u;
    hasWrittenYet_ = false;
    lastWriteAccumMs_ = 0u;
    nextWriteToken_ = 1u;
    clearInFlightAsyncWrite();
    pendingEvent_.reset();
    clearBatch(eventBatch_);
    eventBatchCursor_ = 0u;
    latestCounters_ = {};
    latestLiveStatus_ = {};
    hasLatestStatus_ = false;
    statusSyncPending_ = false;
    statusSyncCursor_ = 0u;
}

void CloudClient::resetSession() {
    clearInFlightAsyncWrite();
    hasAcceptedCycle_ = false;
    hasSubmittedCycle_ = false;
    lastObservedSnapshotVersion_ = 0u;
    status_.lastAcceptedCycleId = 0u;
    status_.lastSubmittedCycleId = 0u;
    pendingEvent_.reset();
    clearBatch(eventBatch_);
    eventBatchCursor_ = 0u;
    status_.hasPendingEvent = false;
    latestCounters_ = {};
    hasLatestStatus_ = false;
    statusSyncCursor_ = 0u;
    statusSyncPending_ = status_.blynkConnected;
    status_.statusSyncPending = statusSyncPending_;
}

CloudError CloudClient::begin(const CloudClientConfig& config) {
    reset();
    if (!clock_.bound() || !transport_.bound()) {
        return CloudError::TransportUnbound;
    }
    if (!validateCloudClientConfig(config)) {
        status_.blynkState = BlynkConnectionState::ConfigInvalid;
        status_.lastFailure = BlynkFailureReason::MissingOrInvalidConfig;
        return CloudError::InvalidConfig;
    }

    config_ = config;
    copyBoundedString(templateIdBuf_, sizeof(templateIdBuf_), config.credentials.templateId);
    copyBoundedString(templateNameBuf_, sizeof(templateNameBuf_), config.credentials.templateName);
    copyBoundedString(authTokenBuf_, sizeof(authTokenBuf_), config.credentials.authToken);
    copyBoundedString(hostBuf_, sizeof(hostBuf_), config.server.host);
    config_.credentials.templateId = templateIdBuf_;
    config_.credentials.templateName = templateNameBuf_;
    config_.credentials.authToken = authTokenBuf_;
    config_.server.host = hostBuf_;

    initialized_ = true;
    autoConnectEnabled_ = true;
    lastSampledMs_ = clock_.nowMs(clock_.context);
    monotonicAccumMs_ = 0u;
    status_.blynkState = BlynkConnectionState::WaitingForWifi;
    status_.deliveryConfirmationSupported = false;
    return CloudError::Ok;
}

void CloudClient::advanceMonotonicClock(uint32_t nowMs) {
    const uint32_t delta = nowMs - lastSampledMs_;
    if (delta <= kHalfU32) {
        monotonicAccumMs_ += static_cast<uint64_t>(delta);
        lastSampledMs_ = nowMs;
    }
}

void CloudClient::clearInFlightAsyncWrite() {
    hasInFlightWrite_ = false;
    inFlightWriteIsStatusSync_ = false;
    inFlightWriteToken_ = 0u;
    inFlightWriteSessionId_ = 0u;
    inFlightWriteStartedAccumMs_ = 0u;
}

void CloudClient::enterBackoff(BlynkFailureReason reason) {
    clearInFlightAsyncWrite();
    status_.blynkConnected = false;
    status_.activeSessionId = 0u;
    status_.lastFailure = reason;
    if (status_.consecutiveFailures < std::numeric_limits<uint32_t>::max()) {
        ++status_.consecutiveFailures;
    }
    status_.currentBackoffMs = computeExponentialBackoffMs(
        config_.policy.initialBackoffMs, config_.policy.maxBackoffMs, status_.consecutiveFailures);
    backoffStartedAccumMs_ = monotonicAccumMs_;
    status_.blynkState = BlynkConnectionState::BackoffWait;
}

void CloudClient::recordSubmittedWrite(bool confirmed, bool updateWriteTimestamp) {
    ++status_.submittedWriteCount;
    if (confirmed) {
        status_.deliveryConfirmationSupported = true;
        ++status_.confirmedDeliveryCount;
    }
    if (updateWriteTimestamp) {
        hasWrittenYet_ = true;
        lastWriteAccumMs_ = monotonicAccumMs_;
    }
}

bool CloudClient::pollAsyncWriteCompletion(bool& eventCompleted) {
    eventCompleted = false;
    if (!hasInFlightWrite_) {
        return true;
    }
    if (!transport_.pollWriteOutcome) {
        clearInFlightAsyncWrite();
        return true;
    }
    const auto outcome = transport_.pollWriteOutcome(
        transport_.context, inFlightWriteSessionId_, inFlightWriteToken_);
    if (outcome == TransportWriteOutcome::Pending) {
        if ((monotonicAccumMs_ - inFlightWriteStartedAccumMs_) <
            static_cast<uint64_t>(config_.policy.connectTimeoutMs)) {
            return false;
        }
        // Timed out waiting for Core-0 worker write disposition: fail closed without advancing cursor.
        clearInFlightAsyncWrite();
        ++status_.partialBatchFailureCount;
        ++status_.disconnectCount;
        transport_.abortConnect(transport_.context, status_.currentAttemptId);
        enterBackoff(BlynkFailureReason::TransportWriteFailed);
        return false;
    }

    const bool wasStatusSync = inFlightWriteIsStatusSync_;
    clearInFlightAsyncWrite();

    if (outcome == TransportWriteOutcome::SubmittedLocally) {
        // Keep lastWriteAccumMs_ from push timestamp so valid 100 ms spacing is preserved without 2x stall.
        recordSubmittedWrite(false, false);
        if (wasStatusSync) {
            if (++statusSyncCursor_ >= kStatusSyncPinCount) {
                statusSyncPending_ = false;
                statusSyncCursor_ = 0u;
                status_.statusSyncPending = false;
            }
        } else if (pendingEvent_.has_value()) {
            if (++eventBatchCursor_ >= eventBatch_.count) {
                hasSubmittedCycle_ = true;
                status_.lastSubmittedCycleId = pendingEvent_->stamped.stage11Event.record.sequenceId;
                ++status_.submittedEventCount;
                pendingEvent_.reset();
                clearBatch(eventBatch_);
                eventBatchCursor_ = 0u;
                status_.hasPendingEvent = false;
                eventCompleted = true;
            }
        }
        return true;
    }

    // RejectedLocal or AmbiguousReset: preserve pendingEvent_ & cursor so FIFO head is NEVER dropped!
    ++status_.partialBatchFailureCount;
    ++status_.disconnectCount;
    transport_.abortConnect(transport_.context, status_.currentAttemptId);
    enterBackoff(BlynkFailureReason::TransportWriteFailed);
    return false;
}

bool CloudClient::pollUrgentPause() {
    if (!status_.blynkConnected || status_.activeSessionId == 0u || !transport_.pollUrgentPause) {
        return false;
    }
    BlynkIncomingCommand cmd{};
    if (!transport_.pollUrgentPause(transport_.context, status_.currentAttemptId, status_.activeSessionId, cmd) ||
        cmd.vpin != config::BlynkPins::kAutoMode || cmd.intValue != 0) {
        return false;
    }
    bool accepted = false;
    processIncomingCommand(cmd, {}, accepted);
    if (accepted) {
        advanceMonotonicClock(clock_.nowMs(clock_.context));
        hasWrittenYet_ = true;
        lastWriteAccumMs_ = monotonicAccumMs_;
    }
    return accepted;
}

void CloudClient::processIncomingCommand(const BlynkIncomingCommand& cmd,
                                         const LocalSafetyGates& gates,
                                         bool& accepted) {
    accepted = false;
    auto reject = [&](BlynkCommandRejectReason reason) {
        status_.lastCommandRejectReason = reason;
        ++status_.rejectedCommandCount;
    };

    if (!status_.blynkConnected || status_.activeSessionId == 0u) {
        reject(BlynkCommandRejectReason::NotConnected);
        return;
    }
    if (cmd.vpin != config::BlynkPins::kAutoMode) {
        reject(BlynkCommandRejectReason::InvalidPin);
        return;
    }
    const bool staleSession = (cmd.sessionId != status_.activeSessionId);
    const bool staleSeq = (cmd.commandSeq == 0u) ||
        (hasAcceptedCommandSeq_ &&
         (cmd.commandSeq == lastAcceptedCommandSeq_ ||
          (cmd.commandSeq - lastAcceptedCommandSeq_) > kHalfU32));
    if (staleSession || staleSeq) {
        reject(BlynkCommandRejectReason::StaleCommand);
        return;
    }
    if (cmd.intValue != 0 && cmd.intValue != 1) {
        reject(BlynkCommandRejectReason::InvalidValue);
        return;
    }

    // Fail-safe asymmetry: V4=0 (Pause/Stop) is always honored immediately in an authenticated session.
    if (cmd.intValue == 0) {
        if (!remotePaused_) {
            statusSyncPending_ = true;
            statusSyncCursor_ = 0u;
            status_.statusSyncPending = true;
        }
        remotePaused_ = true;
        status_.remotePaused = true;
        status_.lastCommandRejectReason = BlynkCommandRejectReason::None;
        hasAcceptedCommandSeq_ = true;
        lastAcceptedCommandSeq_ = cmd.commandSeq;
        ++status_.acceptedCommandCount;
        accepted = true;
        return;
    }

    // V4=1 (Remote Auto-Enable / Resume): strictly reject retained cloud values and validate ALL 10 local gates.
    if (cmd.retained) {
        reject(BlynkCommandRejectReason::StaleCommand);
        return;
    }
    if (!gates.productionArmed) {
        reject(BlynkCommandRejectReason::DisarmedProduction);
        return;
    }
    if (!gates.timingGateClosed) {
        reject(BlynkCommandRejectReason::TimingGateOpen);
        return;
    }
    if (!gates.calibrationReady) {
        reject(BlynkCommandRejectReason::CalibrationNotReady);
        return;
    }
    if (!gates.modelReady) {
        reject(BlynkCommandRejectReason::ModelNotReady);
        return;
    }
    if (gates.hardwareFaultActive) {
        reject(BlynkCommandRejectReason::HardwareFaultActive);
        return;
    }
    if (gates.staleCycleActive || gates.localStopRequested) {
        reject(BlynkCommandRejectReason::LocalGateBlocked);
        return;
    }
    if (!gates.rehomeAuthorized) {
        reject(BlynkCommandRejectReason::RehomeNotAuthorized);
        return;
    }
    if (!gates.gatePathClear || !gates.downstreamClear) {
        reject(BlynkCommandRejectReason::ClearanceNotConfirmed);
        return;
    }

    if (remotePaused_) {
        statusSyncPending_ = true;
        statusSyncCursor_ = 0u;
        status_.statusSyncPending = true;
    }
    remotePaused_ = false;
    status_.remotePaused = false;
    status_.lastCommandRejectReason = BlynkCommandRejectReason::None;
    hasAcceptedCommandSeq_ = true;
    lastAcceptedCommandSeq_ = cmd.commandSeq;
    ++status_.acceptedCommandCount;
    accepted = true;
}

void CloudClient::stepOutboundWrites(const SystemLiveStatus& liveStatus,
                                     uint32_t startedUs,
                                     uint8_t& writesSubmitted,
                                     bool& eventCompleted) {
    writesSubmitted = 0u;
    eventCompleted = false;
    if (!status_.blynkConnected) {
        return;
    }
    if (hasWrittenYet_ &&
        (monotonicAccumMs_ - lastWriteAccumMs_) < static_cast<uint64_t>(config_.policy.minWriteIntervalMs)) {
        return;
    }
    const uint32_t midElapsedUs = clock_.nowUs(clock_.context) - startedUs;
    if (midElapsedUs > config_.policy.maxTickDurationUs) {
        return;
    }

    // Priority 1: live status & counters sync generated on the fly (never stale, zero extra batch RAM).
    if (statusSyncPending_) {
        BlynkPinWrite pin{};
        const auto countersToSync = hasLatestStatus_ ? latestCounters_ : hardware::SortingCountersSnapshot{};
        if (!buildStatusSyncPin(statusSyncCursor_, countersToSync, liveStatus, remotePaused_, pin)) {
            statusSyncPending_ = false;
            statusSyncCursor_ = 0u;
            status_.statusSyncPending = false;
            return;
        }
        bool confirmed = false;
        if (transport_.writePinAsync && transport_.pollWriteOutcome) {
            const uint32_t token = nextNonZeroId(nextWriteToken_);
            if (transport_.writePinAsync(transport_.context, status_.activeSessionId, token, pin, confirmed)) {
                hasInFlightWrite_ = true;
                inFlightWriteIsStatusSync_ = true;
                inFlightWriteToken_ = token;
                inFlightWriteSessionId_ = status_.activeSessionId;
                inFlightWriteStartedAccumMs_ = monotonicAccumMs_;
                hasWrittenYet_ = true;
                lastWriteAccumMs_ = monotonicAccumMs_;
                writesSubmitted = 1u;
            } else {
                ++status_.partialBatchFailureCount;
                ++status_.disconnectCount;
                transport_.abortConnect(transport_.context, status_.currentAttemptId);
                enterBackoff(BlynkFailureReason::TransportWriteFailed);
            }
        } else if (transport_.writePin(transport_.context, status_.activeSessionId, pin, confirmed)) {
            recordSubmittedWrite(confirmed);
            writesSubmitted = 1u;
            if (++statusSyncCursor_ >= kStatusSyncPinCount) {
                statusSyncPending_ = false;
                statusSyncCursor_ = 0u;
                status_.statusSyncPending = false;
            }
        } else {
            ++status_.partialBatchFailureCount;
            ++status_.disconnectCount;
            transport_.abortConnect(transport_.context, status_.currentAttemptId);
            enterBackoff(BlynkFailureReason::TransportWriteFailed);
        }
        return;
    }

    // Priority 2: pending per-fruit event batch (refreshing live V7/V14/V8/V9/V3 pins right before write
    // so stale queued batches NEVER clobber a newer Fault/Pause/Counter while keeping per-fruit pins immutable).
    if (pendingEvent_.has_value() && eventBatchCursor_ < eventBatch_.count) {
        BlynkPinWrite pin = eventBatch_.items[eventBatchCursor_];
        refreshLivePinIfNeeded(pin, liveStatus, remotePaused_, hasLatestStatus_, latestCounters_);
        bool confirmed = false;
        if (transport_.writePinAsync && transport_.pollWriteOutcome) {
            const uint32_t token = nextNonZeroId(nextWriteToken_);
            if (transport_.writePinAsync(transport_.context, status_.activeSessionId, token, pin, confirmed)) {
                hasInFlightWrite_ = true;
                inFlightWriteIsStatusSync_ = false;
                inFlightWriteToken_ = token;
                inFlightWriteSessionId_ = status_.activeSessionId;
                inFlightWriteStartedAccumMs_ = monotonicAccumMs_;
                hasWrittenYet_ = true;
                lastWriteAccumMs_ = monotonicAccumMs_;
                writesSubmitted = 1u;
            } else {
                ++status_.partialBatchFailureCount;
                ++status_.disconnectCount;
                transport_.abortConnect(transport_.context, status_.currentAttemptId);
                enterBackoff(BlynkFailureReason::TransportWriteFailed);
            }
        } else if (transport_.writePin(transport_.context, status_.activeSessionId, pin, confirmed)) {
            recordSubmittedWrite(confirmed);
            writesSubmitted = 1u;
            if (++eventBatchCursor_ >= eventBatch_.count) {
                hasSubmittedCycle_ = true;
                status_.lastSubmittedCycleId = pendingEvent_->stamped.stage11Event.record.sequenceId;
                ++status_.submittedEventCount;
                pendingEvent_.reset();
                clearBatch(eventBatch_);
                eventBatchCursor_ = 0u;
                status_.hasPendingEvent = false;
                eventCompleted = true;
            }
        } else {
            ++status_.partialBatchFailureCount;
            ++status_.disconnectCount;
            transport_.abortConnect(transport_.context, status_.currentAttemptId);
            enterBackoff(BlynkFailureReason::TransportWriteFailed);
        }
    }
}

CloudTickResult CloudClient::tick(const NetworkStatusSnapshot& network,
                                  const SystemLiveStatus& liveStatus,
                                  bool allowNetworkIo) {
    CloudTickResult res{};
    if (!initialized_ || !clock_.bound() || !transport_.bound()) {
        res.error = CloudError::NotConfigured;
        return res;
    }

    const uint32_t startedUs = clock_.nowUs(clock_.context);
    const uint32_t nowMs = clock_.nowMs(clock_.context);
    advanceMonotonicClock(nowMs);
    res.commandAcceptedThisTick = pollUrgentPause();
    res.commandReceivedThisTick = res.commandAcceptedThisTick;

    status_.wifiConnected = network.wifiConnected;
    status_.internetStatus = network.internetStatus;
    status_.ntpSynchronized = network.ntpSynchronized;
    status_.wallClockValid = network.wallClockValid;
    latestLiveStatus_ = liveStatus;

    const BlynkConnectionState priorState = status_.blynkState;

    // Flush any abort deferred from an allowNetworkIo==false tick before issuing new I/O.
    if (allowNetworkIo && pendingAbort_) {
        transport_.abortConnect(transport_.context, pendingAbortAttemptId_);
        pendingAbort_ = false;
        pendingAbortAttemptId_ = 0u;
    }

    if (!network.wifiConnected) {
        if (status_.blynkState == BlynkConnectionState::Connected) {
            if (hasInFlightWrite_) {
                ++status_.partialBatchFailureCount;
                clearInFlightAsyncWrite();
            }
            ++status_.disconnectCount;
            if (allowNetworkIo) {
                transport_.abortConnect(transport_.context, status_.currentAttemptId);
            } else {
                pendingAbort_ = true;
                pendingAbortAttemptId_ = status_.currentAttemptId;
            }
            status_.blynkConnected = false;
            status_.activeSessionId = 0u;
            status_.lastFailure = BlynkFailureReason::WifiUnavailable;
            status_.blynkState = BlynkConnectionState::WaitingForWifi;
        } else if (status_.blynkState == BlynkConnectionState::Connecting) {
            if (allowNetworkIo) {
                transport_.abortConnect(transport_.context, status_.currentAttemptId);
            } else {
                pendingAbort_ = true;
                pendingAbortAttemptId_ = status_.currentAttemptId;
            }
            status_.lastFailure = BlynkFailureReason::WifiUnavailable;
            status_.blynkState = BlynkConnectionState::WaitingForWifi;
        } else if (status_.blynkState == BlynkConnectionState::BackoffWait) {
            status_.currentBackoffMs = 0u;
            status_.lastFailure = BlynkFailureReason::WifiUnavailable;
            status_.blynkState = BlynkConnectionState::WaitingForWifi;
        }
    } else if (allowNetworkIo) {
        switch (status_.blynkState) {
            case BlynkConnectionState::WaitingForWifi:
            case BlynkConnectionState::Disconnected: {
                if (autoConnectEnabled_) {
                    const uint32_t attemptId = nextNonZeroId(nextAttemptId_);
                    status_.currentAttemptId = attemptId;
                    if (transport_.beginConnect(transport_.context, config_.credentials, config_.server, attemptId)) {
                        attemptStartedAccumMs_ = monotonicAccumMs_;
                        status_.blynkState = BlynkConnectionState::Connecting;
                    } else {
                        enterBackoff(BlynkFailureReason::TransportError);
                    }
                }
                break;
            }
            case BlynkConnectionState::BackoffWait: {
                if ((monotonicAccumMs_ - backoffStartedAccumMs_) >= static_cast<uint64_t>(status_.currentBackoffMs)) {
                    const uint32_t attemptId = nextNonZeroId(nextAttemptId_);
                    status_.currentAttemptId = attemptId;
                    if (transport_.beginConnect(transport_.context, config_.credentials, config_.server, attemptId)) {
                        attemptStartedAccumMs_ = monotonicAccumMs_;
                        status_.blynkState = BlynkConnectionState::Connecting;
                    } else {
                        enterBackoff(BlynkFailureReason::TransportError);
                    }
                }
                break;
            }
            case BlynkConnectionState::Connecting: {
                uint32_t reportedAttempt = 0u;
                const auto trSt = transport_.pollStatus(transport_.context, status_.currentAttemptId, reportedAttempt);
                if (reportedAttempt != status_.currentAttemptId) {
                    ++status_.staleCallbackCount;
                } else if (trSt == BlynkTransportStatus::Connected) {
                    status_.blynkState = BlynkConnectionState::Connected;
                    status_.blynkConnected = true;
                    status_.activeSessionId = nextNonZeroId(nextSessionId_);
                    hasAcceptedCommandSeq_ = false;
                    lastAcceptedCommandSeq_ = 0u;
                    status_.consecutiveFailures = 0u;
                    status_.currentBackoffMs = 0u;
                    status_.lastFailure = BlynkFailureReason::None;
                    statusSyncPending_ = true;
                    statusSyncCursor_ = 0u;
                    status_.statusSyncPending = true;
                    break;
                } else if (trSt == BlynkTransportStatus::InvalidToken) {
                    transport_.abortConnect(transport_.context, status_.currentAttemptId);
                    status_.blynkState = BlynkConnectionState::AuthFailed;
                    status_.blynkConnected = false;
                    status_.activeSessionId = 0u;
                    status_.lastFailure = BlynkFailureReason::AuthInvalidToken;
                    ++status_.authFailureCount;
                    break;
                } else if (trSt != BlynkTransportStatus::Connecting) {
                    transport_.abortConnect(transport_.context, status_.currentAttemptId);
                    enterBackoff(trSt == BlynkTransportStatus::ConnectFailed
                                     ? BlynkFailureReason::ConnectFailed
                                     : BlynkFailureReason::ConnectionLost);
                    break;
                }

                if ((monotonicAccumMs_ - attemptStartedAccumMs_) >= static_cast<uint64_t>(config_.policy.connectTimeoutMs)) {
                    transport_.abortConnect(transport_.context, status_.currentAttemptId);
                    enterBackoff(BlynkFailureReason::ConnectTimeout);
                }
                break;
            }
            case BlynkConnectionState::Connected: {
                uint32_t reportedAttempt = 0u;
                const auto trSt = transport_.pollStatus(transport_.context, status_.currentAttemptId, reportedAttempt);
                if (reportedAttempt != status_.currentAttemptId) {
                    ++status_.staleCallbackCount;
                    break;
                }
                if (trSt == BlynkTransportStatus::InvalidToken) {
                    if (hasInFlightWrite_) {
                        ++status_.partialBatchFailureCount;
                        clearInFlightAsyncWrite();
                    }
                    ++status_.disconnectCount;
                    ++status_.authFailureCount;
                    transport_.abortConnect(transport_.context, status_.currentAttemptId);
                    status_.blynkConnected = false;
                    status_.activeSessionId = 0u;
                    status_.lastFailure = BlynkFailureReason::AuthInvalidToken;
                    status_.blynkState = BlynkConnectionState::AuthFailed;
                    break;
                }
                if (trSt != BlynkTransportStatus::Connected) {
                    if (hasInFlightWrite_) {
                        ++status_.partialBatchFailureCount;
                        clearInFlightAsyncWrite();
                    }
                    ++status_.disconnectCount;
                    transport_.abortConnect(transport_.context, status_.currentAttemptId);
                    enterBackoff(BlynkFailureReason::ConnectionLost);
                    break;
                }

                // Reconcile any in-flight Core-0 worker write before issuing another pin or completing event (N-07).
                const bool readyForNextWrite = pollAsyncWriteCompletion(res.eventCompletedThisTick);
                if (!status_.blynkConnected) {
                    break;
                }

                const uint32_t midElapsedUs = clock_.nowUs(clock_.context) - startedUs;
                if (!res.commandReceivedThisTick && midElapsedUs <= config_.policy.maxTickDurationUs) {
                    BlynkIncomingCommand cmd{};
                    if (transport_.pollCommand(transport_.context, status_.activeSessionId, cmd)) {
                        res.commandReceivedThisTick = true;
                        processIncomingCommand(cmd, liveStatus.safetyGates, res.commandAcceptedThisTick);
                        // Protect against Blynk@1.4.0 BLYNK_MSG_LIMIT spin-wait triggered by lastActivityIn.
                        hasWrittenYet_ = true;
                        lastWriteAccumMs_ = monotonicAccumMs_;
                    } else if (readyForNextWrite) {
                        bool stepEventDone = false;
                        stepOutboundWrites(liveStatus, startedUs, res.writesSubmittedThisTick, stepEventDone);
                        res.eventCompletedThisTick = res.eventCompletedThisTick || stepEventDone;
                    }
                }
                break;
            }
            case BlynkConnectionState::AuthFailed:
            case BlynkConnectionState::Uninitialized:
            case BlynkConnectionState::ConfigInvalid:
                break;
        }
    }

    status_.hasPendingEvent = pendingEvent_.has_value();
    status_.statusSyncPending = statusSyncPending_;
    status_.remotePaused = remotePaused_;

    const uint32_t elapsedUs = clock_.nowUs(clock_.context) - startedUs;
    status_.lastTickDurationUs = elapsedUs;
    status_.lastTickOverrun = (elapsedUs > config_.policy.maxTickDurationUs);
    res.elapsedUs = elapsedUs;
    res.stateTransitioned = (status_.blynkState != priorState);
    res.timingOverrun = status_.lastTickOverrun;
    if (status_.lastTickOverrun) {
        ++status_.timingOverrunCount;
        res.error = CloudError::TimingOverrun;
    }
    return res;
}

CloudError CloudClient::observePipeline(const application::SortingOutcomePipeline& pipeline,
                                        const NetworkTimeService& netTime,
                                        const SystemLiveStatus& liveStatus) {
    if (!initialized_) {
        return CloudError::NotConfigured;
    }
    const auto view = pipeline.displayView();
    if (!isValidSystemState(liveStatus.sorterState) || !isValidCountersForBlynk(view.counters)) {
        return CloudError::InvalidPayload;
    }
    latestCounters_ = view.counters;
    latestLiveStatus_ = liveStatus;
    hasLatestStatus_ = true;

    if (!view.lastEvent.has_value() || view.snapshotVersion == lastObservedSnapshotVersion_) {
        return CloudError::Ok;
    }

    StampedEventRecord stamped{};
    if (netTime.stampEventRecord(*view.lastEvent, stamped) != NetworkError::Ok) {
        return CloudError::InvalidPayload;
    }

    const auto err = submitCycleEvent(stamped, view.counters, liveStatus);
    if (err == CloudError::Ok || err == CloudError::DuplicateEvent) {
        lastObservedSnapshotVersion_ = view.snapshotVersion;
    }
    return err;
}

CloudError CloudClient::submitCycleEvent(const StampedEventRecord& stamped,
                                         const hardware::SortingCountersSnapshot& counters,
                                         const SystemLiveStatus& liveStatus) {
    if (!initialized_) {
        return CloudError::NotConfigured;
    }
    if (pendingEvent_.has_value()) {
        ++status_.pendingBusyRejectCount;
        return CloudError::PendingEventBusy;
    }

    const uint32_t cid = stamped.stage11Event.record.sequenceId;
    if (cid != 0u && hasAcceptedCycle_) {
        const bool isDupOrOld = (cid == status_.lastAcceptedCycleId) ||
            ((cid - status_.lastAcceptedCycleId) > kHalfU32);
        if (isDupOrOld) {
            ++status_.duplicateEventRejectCount;
            return CloudError::DuplicateEvent;
        }
    }

    // Build directly into eventBatch_ (zero 1.9 KB stack temporary).
    const auto built = buildEventTelemetryBatch(stamped, counters, liveStatus, remotePaused_, eventBatch_);
    if (built != CloudError::Ok) {
        clearBatch(eventBatch_);
        return built;
    }

    hasAcceptedCycle_ = true;
    status_.lastAcceptedCycleId = cid;
    pendingEvent_ = PendingCloudEvent{stamped, counters, liveStatus};
    eventBatchCursor_ = 0u;
    status_.hasPendingEvent = true;
    latestCounters_ = counters;
    latestLiveStatus_ = liveStatus;
    hasLatestStatus_ = true;
    return CloudError::Ok;
}

CloudError CloudClient::submitHandoverReplayEvent(const PendingCloudEvent& handedEvent) {
    if (!initialized_) {
        return CloudError::NotConfigured;
    }
    if (pendingEvent_.has_value()) {
        ++status_.pendingBusyRejectCount;
        return CloudError::PendingEventBusy;
    }

    const uint32_t cid = handedEvent.stamped.stage11Event.record.sequenceId;
    if (cid != 0u && hasSubmittedCycle_) {
        const bool alreadySubmitted = (cid == status_.lastSubmittedCycleId) ||
            ((cid - status_.lastSubmittedCycleId) > kHalfU32);
        if (alreadySubmitted) {
            ++status_.duplicateEventRejectCount;
            return CloudError::DuplicateEvent;
        }
    }

    // Build directly into eventBatch_ (zero 1.9 KB stack temporary).
    const auto built = buildEventTelemetryBatch(
        handedEvent.stamped, handedEvent.counters, handedEvent.liveStatus, remotePaused_, eventBatch_);
    if (built != CloudError::Ok) {
        clearBatch(eventBatch_);
        return built;
    }

    if (!hasAcceptedCycle_ || (cid != status_.lastAcceptedCycleId && (cid - status_.lastAcceptedCycleId) <= kHalfU32)) {
        hasAcceptedCycle_ = true;
        status_.lastAcceptedCycleId = cid;
    }
    pendingEvent_ = handedEvent;
    eventBatchCursor_ = 0u;
    status_.hasPendingEvent = true;
    if (!hasLatestStatus_) {
        latestCounters_ = handedEvent.counters;
        latestLiveStatus_ = handedEvent.liveStatus;
        hasLatestStatus_ = true;
    }
    return CloudError::Ok;
}

CloudError CloudClient::updateLiveStatus(const hardware::SortingCountersSnapshot& counters,
                                         const SystemLiveStatus& liveStatus) {
    if (!initialized_) {
        return CloudError::NotConfigured;
    }
    if (!isValidSystemState(liveStatus.sorterState) || !isValidCountersForBlynk(counters)) {
        return CloudError::InvalidPayload;
    }
    latestCounters_ = counters;
    latestLiveStatus_ = liveStatus;
    hasLatestStatus_ = true;
    if (status_.blynkConnected) {
        if (hasInFlightWrite_ && inFlightWriteIsStatusSync_) {
            clearInFlightAsyncWrite();
        }
        statusSyncPending_ = true;
        statusSyncCursor_ = 0u;
        status_.statusSyncPending = true;
    }
    return CloudError::Ok;
}

std::optional<PendingCloudEvent> CloudClient::takePendingEventForStage15Handover() {
    if (!pendingEvent_.has_value()) {
        return std::nullopt;
    }
    if (hasInFlightWrite_ && !inFlightWriteIsStatusSync_) {
        clearInFlightAsyncWrite();
    }
    auto out = *pendingEvent_;
    pendingEvent_.reset();
    clearBatch(eventBatch_);
    eventBatchCursor_ = 0u;
    status_.hasPendingEvent = false;
    return out;
}

void CloudClient::discardPendingEvent() {
    if (hasInFlightWrite_ && !inFlightWriteIsStatusSync_) {
        clearInFlightAsyncWrite();
    }
    pendingEvent_.reset();
    clearBatch(eventBatch_);
    eventBatchCursor_ = 0u;
    status_.hasPendingEvent = false;
}

application::SorterPermission CloudClient::computeSorterPermission(const LocalSafetyGates& gates) const {
    application::SorterPermission perm{};
    perm.enabled = gates.allowsAutoSorting() && !remotePaused_;
    perm.stop = gates.localStopRequested || remotePaused_;
    perm.hardwareFault = gates.hardwareFaultActive;
    perm.rehome = gates.rehomeAuthorized;
    perm.gatePathClear = gates.gatePathClear;
    perm.downstreamClear = gates.downstreamClear;
    return perm;
}

void CloudClient::requestDisconnect() {
    if (!initialized_) {
        return;
    }
    clearInFlightAsyncWrite();
    if (transport_.bound()) {
        if (pendingAbort_) {
            transport_.abortConnect(transport_.context, pendingAbortAttemptId_);
            pendingAbort_ = false;
            pendingAbortAttemptId_ = 0u;
        } else if (status_.blynkState == BlynkConnectionState::Connecting ||
                   status_.blynkState == BlynkConnectionState::Connected) {
            transport_.abortConnect(transport_.context, status_.currentAttemptId);
        }
    }
    autoConnectEnabled_ = false;
    status_.blynkConnected = false;
    status_.activeSessionId = 0u;
    status_.consecutiveFailures = 0u;
    status_.currentBackoffMs = 0u;
    statusSyncPending_ = false;
    statusSyncCursor_ = 0u;
    status_.statusSyncPending = false;
    status_.blynkState = BlynkConnectionState::Disconnected;
}

void CloudClient::requestReconnect() {
    if (!initialized_) {
        return;
    }
    autoConnectEnabled_ = true;
    if (status_.blynkState == BlynkConnectionState::AuthFailed ||
        status_.blynkState == BlynkConnectionState::BackoffWait) {
        status_.currentBackoffMs = 0u;
        status_.blynkState = BlynkConnectionState::WaitingForWifi;
    }
}

// --- Preserved Phase 0 compatibility API ---
CloudError CloudClient::begin() {
    return CloudError::NotConfigured;
}

void CloudClient::tick(uint32_t) {}

CloudError CloudClient::publishRecord(const models::SortingRecord&,
                                      const hardware::SortingCountersSnapshot&,
                                      const char*,
                                      const char*) {
    if (!initialized_) {
        return CloudError::NotConfigured;
    }
    return status_.blynkConnected ? CloudError::InvalidPayload : CloudError::Offline;
}

CloudError CloudClient::enqueueOfflineRecord(const models::SortingRecord&) {
    return CloudError::DeferredToStage15;
}

bool CloudClient::isAutoModeEnabled() const {
    return initialized_ && !remotePaused_ && latestLiveStatus_.safetyGates.allowsAutoSorting();
}

ConnectionState CloudClient::connectionState() const {
    if (status_.blynkConnected) {
        return ConnectionState::Connected;
    }
    if (status_.blynkState == BlynkConnectionState::Connecting) {
        return ConnectionState::CloudConnecting;
    }
    if (status_.wifiConnected) {
        return ConnectionState::WifiConnecting;
    }
    return ConnectionState::Disconnected;
}

bool CloudClient::isOnline() const {
    return status_.blynkConnected;
}

bool CloudClient::isTimeSynced() const {
    return status_.ntpSynchronized;
}

}  // namespace orange_sorter::cloud
