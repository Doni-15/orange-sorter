#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "application/SortingEventLogger.hpp"

namespace event_log_test {

using namespace orange_sorter;
using namespace orange_sorter::application;
using namespace orange_sorter::models;

// Independent RFC-4180 single-row CSV parser (zero shared code with production formatter).
struct ParsedCsvRow {
    bool ok = false;
    std::vector<std::string> fields;
};

inline ParsedCsvRow parseSingleCsvRow(const char* raw, std::size_t len) {
    ParsedCsvRow out{};
    if (!raw || len == 0 || raw[len - 1] != '\n') {
        return out;
    }
    const std::size_t end = len - 1;
    std::size_t i = 0;
    while (true) {
        std::string field;
        if (i < end && raw[i] == '"') {
            ++i;
            bool closed = false;
            while (i < end) {
                if (raw[i] == '"') {
                    if (i + 1 < end && raw[i + 1] == '"') {
                        field.push_back('"');
                        i += 2;
                    } else {
                        ++i;
                        closed = true;
                        break;
                    }
                } else {
                    field.push_back(raw[i++]);
                }
            }
            if (!closed) {
                return {};
            }
            if (i < end && raw[i] != ',') {
                return {};
            }
        } else {
            while (i < end && raw[i] != ',') {
                if (raw[i] == '"' || raw[i] == '\r' || raw[i] == '\n') {
                    return {};
                }
                field.push_back(raw[i++]);
            }
        }
        out.fields.push_back(field);
        if (i == end) {
            break;
        }
        if (raw[i] == ',') {
            ++i;
        } else {
            return {};
        }
    }
    out.ok = true;
    return out;
}

inline std::string quoteCsvIfNeeded(const std::string& s) {
    if (s.find_first_of(",\"\r\n") == std::string::npos) {
        return s;
    }
    std::string q = "\"";
    for (char c : s) {
        if (c == '"') q.push_back('"');
        q.push_back(c);
    }
    q.push_back('"');
    return q;
}

// Independent golden-record CSV builder derived directly from specification (not production code).
inline std::string buildExpectedGoldenCsvRow(
    uint32_t cycleId,
    std::optional<uint32_t> attemptId,
    uint32_t uptimeMs,
    const char* disposition,
    const char* reason,
    std::optional<ColorReading> color,
    std::optional<SizeReading> size,
    const char* sizeCat,
    const char* maturityCat,
    const char* businessGrade,
    const char* targetBin,
    std::optional<float> guideCmdDeg,
    bool openAccepted,
    bool commandedOpen,
    bool chamberExit,
    std::optional<uint32_t> profileId,
    const char* calOrigin,
    const char* modelVersion
) {
    char num[64];
    std::string row;
    row += std::to_string(cycleId) + ",";
    if (attemptId) row += std::to_string(*attemptId);
    row += ",";
    row += std::to_string(uptimeMs) + ",UPTIME_MS,";
    row += std::string(disposition) + "," + std::string(reason) + ",";
    if (color) {
        row += std::to_string(color->red) + "," + std::to_string(color->green) + "," +
               std::to_string(color->blue) + "," + std::to_string(color->clear);
    } else {
        row += ",,,";
    }
    row += ",";
    if (size) {
        std::snprintf(num, sizeof(num), "%.2f,%.2f,%.2f",
                      static_cast<double>(size->rawDistanceMm),
                      static_cast<double>(size->estimatedDiameterMm),
                      static_cast<double>(size->estimatedDiameterMm / 10.0f));
        row += num;
    } else {
        row += ",,";
    }
    row += ",";
    row += std::string(sizeCat) + "," + std::string(maturityCat) + "," +
           std::string(businessGrade) + "," + std::string(targetBin) + ",";
    if (guideCmdDeg) {
        std::snprintf(num, sizeof(num), "%.1f", static_cast<double>(*guideCmdDeg));
        row += num;
    }
    row += ",";
    row += (openAccepted ? "1," : "0,");
    row += (commandedOpen ? "1," : "0,");
    row += (chamberExit ? "1," : "0,");
    if (profileId) row += std::to_string(*profileId);
    row += ",";
    row += std::string(calOrigin) + ",";
    row += quoteCsvIfNeeded(modelVersion);
    row += "\n";
    return row;
}

// Independent golden-record EventLine builder derived directly from specification.
inline std::string buildExpectedGoldenEventLine(
    uint32_t cycleId,
    std::optional<uint32_t> attemptId,
    uint32_t uptimeMs,
    const char* disposition,
    const char* reason,
    std::optional<ColorReading> color,
    std::optional<SizeReading> size,
    const char* sizeCat,
    const char* maturityCat,
    const char* businessGrade,
    const char* targetBin,
    std::optional<float> guideCmdDeg,
    bool openAccepted,
    bool commandedOpen,
    bool chamberExit,
    std::optional<uint32_t> profileId,
    const char* calOrigin,
    const char* modelVersion
) {
    char num[64];
    std::string line = "EVT cycle=" + std::to_string(cycleId) + " attempt=";
    line += attemptId ? std::to_string(*attemptId) : "--";
    line += " t=" + std::to_string(uptimeMs) + "ms[UPTIME_MS] disp=" + disposition +
            " reason=" + reason + " rgb=";
    if (color) {
        line += std::to_string(color->red) + "," + std::to_string(color->green) + "," +
                std::to_string(color->blue) + "," + std::to_string(color->clear);
    } else {
        line += "--";
    }
    line += " d=";
    if (size) {
        std::snprintf(num, sizeof(num), "%.2fmm(%.2fcm)",
                      static_cast<double>(size->estimatedDiameterMm),
                      static_cast<double>(size->estimatedDiameterMm / 10.0f));
        line += num;
    } else {
        line += "--";
    }
    line += " size=" + std::string(sizeCat && sizeCat[0] ? sizeCat : "--");
    line += " mat=" + std::string(maturityCat && maturityCat[0] ? maturityCat : "--");
    line += " grade=" + std::string(businessGrade && businessGrade[0] ? businessGrade : "--");
    line += " bin=" + std::string(targetBin && targetBin[0] ? targetBin : "--");
    line += " s2_cmd=";
    if (guideCmdDeg) {
        const float deg = (std::fabs(*guideCmdDeg) < 0.05f) ? 0.0f : *guideCmdDeg;
        std::snprintf(num, sizeof(num), "%.1fdeg", static_cast<double>(deg));
        line += num;
    } else {
        line += "--deg";
    }
    line += " gate=" + std::string(openAccepted ? "1," : "0,") +
            (commandedOpen ? "1," : "0,") + (chamberExit ? "1" : "0");
    line += " cal=";
    if (profileId) {
        line += std::to_string(*profileId) + ":" + calOrigin;
    } else {
        line += "--:--";
    }
    line += " model=" + std::string(modelVersion && modelVersion[0] ? modelVersion : "--") + "\n";
    return line;
}

// Strict behavioral Serial sink double (STD-TEST-01).
struct FakeSerialSink {
    bool isReady = true;
    std::size_t txSpace = 128u;
    std::optional<std::size_t> forceWriteCap{};
    bool failNextWriteZero = false;
    bool corruptWriteOversize = false;
    std::string written;
    unsigned readyCalls = 0;
    unsigned availCalls = 0;
    unsigned writeCalls = 0;
    std::vector<std::size_t> writeRequestSizes;

    SerialOutputPort port() {
        return {
            this,
            [](void* ctx) {
                auto& s = *static_cast<FakeSerialSink*>(ctx);
                ++s.readyCalls;
                return s.isReady;
            },
            [](void* ctx) -> std::size_t {
                auto& s = *static_cast<FakeSerialSink*>(ctx);
                ++s.availCalls;
                return s.isReady ? s.txSpace : 0u;
            },
            [](void* ctx, const uint8_t* data, std::size_t len) -> std::size_t {
                auto& s = *static_cast<FakeSerialSink*>(ctx);
                ++s.writeCalls;
                s.writeRequestSizes.push_back(len);
                if (!s.isReady || s.txSpace == 0 || len == 0) {
                    return 0u;
                }
                if (s.failNextWriteZero) {
                    s.failNextWriteZero = false;
                    return 0u;
                }
                if (s.corruptWriteOversize) {
                    s.corruptWriteOversize = false;
                    return len + 1u;
                }
                std::size_t n = len < s.txSpace ? len : s.txSpace;
                if (s.forceWriteCap && n > *s.forceWriteCap) {
                    n = *s.forceWriteCap;
                }
                s.written.append(reinterpret_cast<const char*>(data), n);
                s.txSpace -= n;
                return n;
            }
        };
    }
};

inline CycleOutcome makeValidSuccessOutcome(
    uint32_t cycleId = 1u,
    uint32_t attemptId = 10u,
    uint32_t uptimeMs = 5'000u,
    MaturityCategory maturity = MaturityCategory::Matang,
    SizeCategory sizeCat = SizeCategory::Sedang,
    float rawDistMm = 102.8f,
    float diamMm = 70.0f,
    const char* modelVer = "RULE_BASELINE_v1"
) {
    CycleOutcome out{};
    out.cycleId = cycleId;
    out.uptimeMs = uptimeMs;
    out.disposition = CycleDisposition::Success;
    out.reason = CycleReason::None;
    out.attemptId = attemptId;
    FruitMeasurement m{};
    m.sequenceId = attemptId;
    m.color = {1200u, 850u, 320u, 2500u, true, uptimeMs - 200u};
    m.size = {rawDistMm, diamMm, true, uptimeMs - 150u};
    m.complete = true;
    m.provenance = {42u, CalibrationOrigin::Synthetic};
    out.measurement = m;
    out.labels = {maturity, sizeCat, TargetBin::None, BusinessGrade::Unknown, true, modelVer};
    const auto route = classification::mapSortingDecision(*out.labels, m.provenance);
    out.route = route;
    out.guideCommandDeg = *hardware::SortingActuator::angleForBin(route.targetBin);
    out.openAccepted = true;
    out.commandedOpen = true;
    out.chamberExit = true;
    return out;
}

}  // namespace event_log_test
