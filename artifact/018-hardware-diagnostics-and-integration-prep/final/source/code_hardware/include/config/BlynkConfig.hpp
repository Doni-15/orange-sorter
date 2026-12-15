#pragma once

#include <cstdint>

namespace orange_sorter::config {
    /**
     * @brief FINAL Unified Blynk Cloud Datastream & Virtual Pin Contract.
     *
     * Academic Alignment (SINGLE ACTIVE MAPPING — DO NOT DUPLICATE):
     * - Preserves V0..V4 from Modul 14 Slide 8 & Slide 21.
     * - Extends V5..V14 to satisfy Official Assignment (Bagian B & Tahap 5) and Modul 15
     *   (Size Category + Business Grade + System Ready LED).
     * - Deviations from Figma DS-1801, SW-002, and Modul 15 Slide 12 are documented in
     *   `docs/08-blynk.md` and `docs/11-requirements-traceability.md`.
     *
     * Security Rule:
     * - NEVER store real WiFi passwords or Blynk auth tokens in this file.
     * - Copy `include/config/Secrets.hpp.example` to `include/config/Secrets.hpp` (gitignored)
     *   when implementing Phase 13-14.
     */
    struct BlynkPins {
        // --- Preserved Modul 14 Baseline (V0..V4) ---
        static constexpr uint8_t kRed = 0;                     // V0  | Integer | ESP -> Cloud | Red channel
        static constexpr uint8_t kDiameterCm = 1;              // V1  | Double  | ESP -> Cloud | Estimated diameter (cm)
        static constexpr uint8_t kMaturityCategoryId = 2;      // V2  | Integer | ESP -> Cloud | -1=Unknown, 0=Mentah, 1=Set.Matang, 2=Matang
        static constexpr uint8_t kMatangCounter = 3;           // V3  | Integer | ESP -> Cloud | W3 Matang cumulative counter
        static constexpr uint8_t kAutoMode = 4;                // V4  | Integer | Cloud -> ESP | 0=Pause/Manual, 1=Auto

        // --- Extended Official Assignment & Modul 15 Fields (V5..V14) ---
        static constexpr uint8_t kGreen = 5;                   // V5  | Integer | ESP -> Cloud | Green channel
        static constexpr uint8_t kBlue = 6;                    // V6  | Integer | ESP -> Cloud | Blue channel
        static constexpr uint8_t kSystemStatus = 7;            // V7  | String  | ESP -> Cloud | State/health text (e.g. READY, OFFLINE, FAULT)
        static constexpr uint8_t kMentahCounter = 8;           // V8  | Integer | ESP -> Cloud | W1 Mentah cumulative counter
        static constexpr uint8_t kSetengahMatangCounter = 9;   // V9  | Integer | ESP -> Cloud | W2 Setengah Matang cumulative counter
        static constexpr uint8_t kServoStatus = 10;            // V10 | String  | ESP -> Cloud | Active S1/S2 position summary
        static constexpr uint8_t kEventLog = 11;               // V11 | String  | ESP -> Cloud | Terminal event log line
        static constexpr uint8_t kSizeCategory = 12;           // V12 | String  | ESP -> Cloud | Kecil / Sedang / Besar / Unknown
        static constexpr uint8_t kBusinessGrade = 13;          // V13 | String  | ESP -> Cloud | Ekonomis / Standar / Premium / N/A
        static constexpr uint8_t kSystemReadyIndicator = 14;   // V14 | Integer | ESP -> Cloud | 0=Not Ready, 1=Ready (LED widget)
    };

    struct BlynkRuntimeConfig {
        static constexpr uint32_t kWifiReconnectIntervalMs = 15000u;  // [PROVISIONAL] Non-blocking retry interval in IDLE
        static constexpr uint32_t kBlynkConnectTimeoutMs = 5000u;     // [PROVISIONAL] Non-blocking connect guard
        static constexpr int32_t kNtpGmtOffsetSec = 7 * 3600;         // [VERIFIED] WIB (UTC+7, Medan / USU)
        static constexpr int32_t kNtpDaylightOffsetSec = 0;           // [VERIFIED] Indonesia has no DST
        static constexpr const char* kNtpServerPrimary = "pool.ntp.org";
        static constexpr const char* kNtpServerBackup = "time.nist.gov";
    };
}  // namespace orange_sorter::config
