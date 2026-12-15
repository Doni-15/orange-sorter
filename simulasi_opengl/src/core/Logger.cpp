#include "core/Logger.hpp"

namespace sim {

void Logger::log(LogLevel lvl, float simTime, const std::string& msg) {
    if (entries_.size() >= kMaxEntries) entries_.pop_front();
    entries_.push_back(LogEntry{simTime, lvl, msg});
}

} // namespace sim
