#pragma once

#include <cstdarg>
#include <cstdint>
#include <cstdio>

#ifdef ARDUINO
#include <Arduino.h>
#endif

#ifndef ORANGE_SORTER_LOG_LEVEL
#define ORANGE_SORTER_LOG_LEVEL 3
#endif

namespace orange_sorter::utils {
    enum class LogLevel : uint8_t {
        None = 0,
        Error = 1,
        Warn = 2,
        Info = 3,
        Debug = 4
    };

    /**
     * @brief Lightweight, zero-heap-allocation structured logging foundation.
     *
     * Uses a fixed stack buffer and compile-time level filtering (`ORANGE_SORTER_LOG_LEVEL`)
     * to keep RAM usage predictable on ESP32 and allow pure C++ compilation on host native builds.
     */
    class Logger {
    public:
        static constexpr size_t kMaxMessageBytes = 192u;

        static void logf(LogLevel level, const char* tag, const char* fmt, ...) {
            if (static_cast<uint8_t>(level) > static_cast<uint8_t>(ORANGE_SORTER_LOG_LEVEL) ||
                level == LogLevel::None) {
                return;
            }

            char msg[kMaxMessageBytes];
            va_list args;
            va_start(args, fmt);
            std::vsnprintf(msg, sizeof(msg), fmt, args);
            va_end(args);

    #ifdef ARDUINO
            Serial.printf(
                "[%8lu][%s][%s] %s\r\n",
                static_cast<unsigned long>(millis()),
                levelLabel(level),
                tag != nullptr ? tag : "SYS",
                msg
            );
    #else
            std::printf(
                "[%s][%s] %s\n",
                levelLabel(level),
                tag != nullptr ? tag : "SYS",
                msg
            );
    #endif
        }

        static const char* levelLabel(LogLevel level) {
            switch (level) {
                case LogLevel::Error: return "ERR";
                case LogLevel::Warn:  return "WRN";
                case LogLevel::Info:  return "INF";
                case LogLevel::Debug: return "DBG";
                case LogLevel::None:
                default:              return "OFF";
            }
        }
    };
}  // namespace orange_sorter::utils

#define OS_LOG_ERROR(tag, fmt, ...) \
    ::orange_sorter::utils::Logger::logf(::orange_sorter::utils::LogLevel::Error, (tag), (fmt), ##__VA_ARGS__)
#define OS_LOG_WARN(tag, fmt, ...) \
    ::orange_sorter::utils::Logger::logf(::orange_sorter::utils::LogLevel::Warn, (tag), (fmt), ##__VA_ARGS__)
#define OS_LOG_INFO(tag, fmt, ...) \
    ::orange_sorter::utils::Logger::logf(::orange_sorter::utils::LogLevel::Info, (tag), (fmt), ##__VA_ARGS__)
#define OS_LOG_DEBUG(tag, fmt, ...) \
    ::orange_sorter::utils::Logger::logf(::orange_sorter::utils::LogLevel::Debug, (tag), (fmt), ##__VA_ARGS__)
