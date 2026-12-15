# Stage 13 — Non-Blocking WiFi & NTP Time Synchronization Implementation Plan

**Waktu:** `2026-12-13T19:36:00+07:00` (WIB)  
**Agent / Runtime:** Antigravity CLI (`agy`) · Native inline execution  
**Status:** `APPROVED FOR LOCAL IMPLEMENTATION` (otorisasi Doni: `APPROVE STAGE 13 — NON-BLOCKING WIFI & NTP TIME SYNCHRONIZATION`, berdasarkan `STD-DEV-01`, tanpa perubahan schema CSV Stage 11 atau kontrak material Stage 10B/11/12).  
**Baseline:** `Doni-15/orange-sorter`, branch `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`. Stage 0–9, 10A–10B, 11, & 12 `LOCAL ACCEPTED AND ARCHIVED`. Baseline regresi: **232/232** native & ASan/UBSan PASS, **10/10** ESP32 builds PASS. Production timing gate `OPEN`, firmware produksi `DISARMED`.

---

## 1. Audit SDK Arduino-ESP32 (`4.30312.261116` / 3.3.12) & Implikasi Option A

Inspeksi read-only langsung pada source SDK terkunci di `~/.platformio/packages/framework-arduinoespressif32/`:
- **`getLocalTime(struct tm*, uint32_t ms)` (`cores/esp32/esp32-hal-time.c:115-127`):** menggunakan blocking loop `while ((millis()-start) <= ms) { ... delay(10); }`. **DILARANG** pada runtime non-blocking; Stage 13 menggunakan query non-blocking epoch/clock + konversi kalender sipil murni (zero heap, zero global `tzset()` dependency).
- **`configTime()` (`cores/esp32/esp32-hal-time.c:52-79`):** mengambil `LOCK_TCPIP_CORE()`, memanggil `sntp_stop()`/`sntp_init()`, lalu `setenv("TZ")`/`tzset()`. Resolusi DNS dan paket SNTP berjalan asinkron di lwIP task, namun lock TCPIP core tidak dijamin `< 4,000 µs` tanpa pengukuran empiris.
- **`WiFi.STA.begin()` (`libraries/WiFi/src/STA.cpp:310-323`) & `WiFi.mode()` (`WiFiGeneric.cpp:602-650`):** memanggil `waitStatusBits(ESP_NETIF_STARTED_BIT, 1000)` (dapat memblokir hingga `1,000 ms`) serta inisialisasi RF/PHY pada cold start — wajib berada di luar armed `≤ 4 ms` control loop.
- **`STAClass::connect(ssid, ...)` (`STA.cpp:379-384, 544-552`):** jika sedang connected, memanggil `disconnect(true, 1000)` yang memakai `delay(5)` hingga `1,000 ms`; `waitForConnectResult()` (`STA.cpp:588-598`) memakai `delay(100)` — **DILARANG**.
- **`STAClass::_autoReconnect` (`STA.cpp:170-173, 239`):** default **`true`**, memicu reconnect otomatis tanpa backoff di setiap `ARDUINO_EVENT_WIFI_STA_DISCONNECTED`. Adapter target ESP32 wajib memanggil `WiFi.setAutoReconnect(false)` sehingga hanya state machine Stage 13 yang mengendalikan bounded backoff.
- **`STAClass::status()` (`STA.cpp:251-253`):** `O(1)` membaca `_status`; `esp_wifi_connect()` / `localIP()` tetap melakukan IPC ke WiFi/netif task sehingga wajib diukur melalui protokol empiris ([`002-empirical-protocol.md`](002-empirical-protocol.md)).
- **Keputusan Timing Gate:** Production timing gate tetap **`OPEN`**. Network service dibatasi budget strict healthy tick `maxTickDurationUs <= SystemConfig::kHealthyTickUs (4,000 µs)` dan **tidak berhak** memakai allowance `8,000 µs` milik fault cleanup acquisition.

---

## 2. Tujuan, Scope & Non-Goals

- **File Baru / Terdampak:**
  - Baru: `code_hardware/include/cloud/NetworkTimeService.hpp`
  - Baru: `code_hardware/src/cloud/NetworkTimeService.cpp`
  - Baru: `code_hardware/test/native/test_network_time/` (`Oracle.hpp`, `Behavior.hpp`, `Integration.hpp`, `test_main.cpp`)
  - Modifikasi minimal: `code_hardware/platformio.ini` (hanya menambah `+<cloud/NetworkTimeService.cpp>` pada `[env:native]` `build_src_filter`; seluruh section ESP32 tetap identik byte-per-byte dengan `12/final/source/platformio.ini`).
  - Protokol empiris & laporan: `artifact/014-stage-13-wifi-ntp/`.
- **Non-Goals (Sengaja Tidak Diubah):**
  - Tidak mengubah `OrangeSorter.{hpp,cpp}`, `SortingEventLogger.{hpp,cpp}`, `SortingCounters.{hpp,cpp}`, `SortingOutcomePipeline.{hpp,cpp}`, `Display.{hpp,cpp}`, `CloudClient.hpp`, `SortingRecord.hpp`, `BlynkConfig.hpp`, `SystemConfig.hpp`, `Secrets.hpp.example`, `main.cpp`, BOM/GPIO/wiring, `simulasi_opengl/`, atau arsip `final/` sebelumnya.
  - Tidak mengimplementasikan Blynk telemetry (`V0–V14`, Stage 14), offline record queue/flash persistence (Stage 15), captive portal, credential manager, worker FreeRTOS task tambahan, atau flashing/arming.
  - **Open integration requirement tercatat:** full OLED refresh masih dilarang di armed `Idle` dan fase aktif (Stage 12); pembaruan OLED selama operasi normal tetap terbuka sebelum full-system acceptance.

---

## 3. Arsitektur Stage 13 (`NetworkTimeService`)

### A. Konfigurasi Terpisah Berbasis SSOT
- `WifiCredentials` (`ssid`, `password`, `channel` opsional) — menolak null/kosong/placeholder `"REPLACE_WITH_WIFI_SSID"`/`"REPLACE_WITH_WIFI_PASSWORD"`, panjang >32/>64, dan karakter kontrol; mendukung password kosong `""` untuk open network (`"Wokwi-GUEST"`). Tidak pernah menyalin/mencetak password ke snapshot atau log.
- `WifiRetryPolicy` (`connectTimeoutMs`, `initialBackoffMs`, `maxBackoffMs`, `maxTickDurationUs <= SystemConfig::kHealthyTickUs`).
- `NtpConfig` (`primaryServer`, `backupServer`, `syncTimeoutMs`, `resyncIntervalMs`, `retryBackoffMs`, `maxRetryBackoffMs`, `maxSyncAgeMs`) — default berasal dari SSOT `config::BlynkRuntimeConfig`.
- `TimezoneConfig` (`utcOffsetSec`, `daylightOffsetSec`) — default WIB `UTC+7` (`BlynkRuntimeConfig::kNtpGmtOffsetSec = 25200`, `daylightOffsetSec = 0`).

### B. Pemisahan 4 Status Jaringan & Waktu (`NetworkStatusSnapshot`)
- `WifiState`: `Uninitialized`, `ConfigInvalid`, `Disconnected`, `Connecting`, `Connected`, `BackoffWait`.
- `InternetReachability`: `Unknown`, `NtpReachable`, `NtpUnreachable` (WiFi connected != Internet available!).
- `TimeSyncState`: `Unsynchronized`, `SyncRequested`, `Synchronized`, `SyncStale`.
- `bool wifiConnected`, `bool hasValidIp`, `uint32_t ipv4`, `bool ntpSynchronized`, `bool wallClockValid`, `bool syncStale`, **`bool blynkConnected` (selalu `false` di Stage 13)**, `uint32_t currentBackoffMs`, `uint32_t consecutiveWifiFailures`, `uint32_t consecutiveNtpFailures`, `uint32_t syncCount`, `int64_t lastClockCorrectionSec`, `uint32_t timingOverrunCount`, `uint32_t lastTickDurationUs`.

### C. Isolasi Transport & Monotonic Clock (Zero Blocking Loops)
- `MonotonicClockPort` (`nowMs`, `nowUs`), `WifiTransportPort` (`beginConnect`, `abortAttempt`, `pollStatus`, `readIpv4`), `NtpTransportPort` (`startSync`, `stopSync`, `pollUtcEpoch`).
- `tick(bool allowNetworkIo = true)` mengukur durasi aktual lewat `clock_.nowUs()`, melakukan maksimal **1 bounded state step** per tick (tidak pernah reconnect setiap tick; backoff eksponensial terikat `min(maxBackoff, initial << min(n-1, 16))`), mendeteksi stale attempt/sync sequence ID, dan melapor `NetworkError::TimingOverrun` jika transport melampaui `maxTickDurationUs` (`≤ 4,000 µs`).

### D. Semantik Wall-Clock, Holdover & Timestamp Kejadian (`CycleOutcome::uptimeMs`)
- Monotonic 64-bit accumulator (`monotonicAccumMs_`) maju secara incremental dengan `uint32_t delta = nowMs - lastSampledMs_` → aman melintasi berkali-kali rollover `uint32_t`.
- Valid epoch window: `[2024-01-01T00:00:00Z (1704067200), 2100-01-01T00:00:00Z (4102444800))`.
- WiFi disconnect pasca-sync **tidak** membatalkan wall-clock: sumber berubah ke `TimestampSource::WallClockHoldover` (terus berjalan dari anchor monotonic), sambil melacak `syncAgeMs` & `syncStale` ketika `syncAgeMs > maxSyncAgeMs`.
- Forward/backward wall-clock correction dicatat pada `lastClockCorrectionSec` sambil menyimpan `previousAnchor` agar kejadian tepat sebelum resync tetap terpetakan akurat dan kejadian yang sudah di-stamp menjadi `StampedEventRecord` bersifat **immutable** (waktu kejadian `CycleOutcome::uptimeMs`, bukan waktu retry/pengiriman).
- Kejadian sebelum `firstSyncAccumMs_` (startup tanpa internet / sebelum NTP pertama valid) **tidak pernah** dikarang timestamp absolutnya: menghasilkan `TimestampSource::UptimeOnly` dengan `utcIso8601 = ""` dan `localWibIso = ""`, tetap 100% kompatibel dengan Stage 11 `SortingEventRecord` & CSV 24-kolom (`UPTIME_MS`).
- `stampEventRecord(const SortingEventRecord&, StampedEventRecord&)` membungkus `SortingEventRecord` Stage 11 utuh + `models::SortingRecord stampedRecord` (mengisi `timestampIso` dengan WIB `"YYYY-MM-DD HH:MM:SS"` saat valid atau `""` saat `UptimeOnly`) + `ResolvedTimestamp`.

---

## 4. Matriks Pengujian & Mutasi Terarah (`STD-TEST-01`–`08`)

- **Pengujian Wajib:** initial connect success & timeout, invalid credentials/placeholders/missing config, open network (`Wokwi-GUEST`), AP unavailable, disconnect saat sorting aktif, reconnect pasca beberapa kegagalan, bounded backoff boundary, repeated/duplicate/stale callbacks, WiFi connected tanpa internet / NTP unavailable, invalid epoch (`0`, `<2024`, `>=2100`), valid sync, forward/backward wall-clock adjustment, ISO UTC & WIB UTC+7 formatting (termasuk leap year & rollover tanggal), monotonic `uint32_t` rollover, NTP retry tanpa menghambat sorting, record timestamp integrity (anti-backfill pre-sync events, immutable stamped snapshot, holdover setelah WiFi putus, sync stale aging), network status snapshot consistency, long offline operation, reconnect tanpa duplicate outcome pada `OrangeSorter` + `SortingOutcomePipeline`, transport timing overrun (`> 4,000 µs`), fault injection di setiap transisi, independent reference oracle, exhaustive small-domain matrix, dan fixed-seed randomized sequence (≥ 2,000 langkah, seed `0xEC010013`).
- **Mutasi Terarah (≥ 18 mutasi non-ekuivalen):**
  - Skip IP validation (connected tanpa IP), reconnect tanpa menunggu backoff, lupa stop/abort saat connect timeout, terima placeholder credentials, izinkan `maxTickDurationUs > 4000 µs`, abaikan timing overrun, terima invalid epoch, abaikan stale sync sequence, hapus wall-clock saat WiFi disconnect, karang timestamp untuk event sebelum sync pertama, salah offset WIB UTC+7, salah konversi kalender kabisat, ubah event lama saat clock adjustment, samakan `wifiConnected` dengan `ntpSynchronized` atau `blynkConnected`, izinkan network I/O saat `allowNetworkIo == false`, abaikan `syncStale`, lupa reset backoff saat connect sukses, lupa tutup NTP sync aktif saat WiFi drop.
