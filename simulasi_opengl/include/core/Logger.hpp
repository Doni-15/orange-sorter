#pragma once
#include <string>
#include <deque>
#include <ctime>

namespace sim {

enum class LogLevel { Info, Warn, Error, Event };

struct LogEntry {
    float simTimeSec = 0.0f;
    LogLevel level = LogLevel::Info;
    std::string message;
};

class Logger {
public:
    void log(LogLevel lvl, float simTime, const std::string& msg);
    void clear() { entries_.clear(); }
    const std::deque<LogEntry>& entries() const { return entries_; }

private:
    std::deque<LogEntry> entries_;
    static constexpr size_t kMaxEntries = 200;
};

} // namespace sim
