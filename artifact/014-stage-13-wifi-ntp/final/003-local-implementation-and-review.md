# Stage 13 — Non-Blocking WiFi & NTP Time Synchronization: Local Implementation, Remediation & Independent Review Report

## 1. Metadata & Status

- **Waktu selesai:** `2026-12-13T21:25:00+07:00` (WIB)
- **Agent / Runtime:** Antigravity CLI (`agy`) · Native inline execution + independent read-only `research` subagent (`8541c20d-be77-4675-a7ee-17f1ab482ee6`)
- **Stage & Jenis Pekerjaan:** Stage 13 — Non-Blocking WiFi Connection Management & NTP Time Synchronization (Implementasi lokal, TDD RED→GREEN, remediasi review, verifikasi mutasi/sanitizer/build, protokol empiris)
- **Status Lokal:** **`READY FOR LOCAL REVIEW`** (menunggu acceptance eksplisit Doni sebelum arsip `artifact/014-stage-13-wifi-ntp/final/` dibuat)
- **Status Stage 13 Keseluruhan:** `PARTIAL` (runtime jaringan aktual, Wokwi runtime, dan validasi timing ESP32 fisik tetap `NOT RUN` / `PENDING_PHYSICAL_VALIDATION` sesuai [`002-empirical-protocol.md`](002-empirical-protocol.md))
- **Status Gate Proyek:** Production timing gate **`OPEN`** · Production firmware **`DISARMED`**

---

## 2. Baseline & Konteks Working Tree

- **Repository:** `Doni-15/orange-sorter`
- **Branch:** `master`
- **HEAD:** `89e05c1a25a2f7be879b9d2321c39224c37d5be2`
- **Checkpoint Sebelum Stage 13:** Stage 0–9, 10A, 10B (`10b/final/`), Stage 11 (`012-stage-11-event-logging/final/`), dan Stage 12 (`013-stage-12-counters/final/`) seluruhnya **`LOCAL ACCEPTED AND ARCHIVED`**.
- **Perubahan Pengguna yang Dipertahankan:** 4 header pre-Stage-12 yang dirapikan whitespace-only oleh Doni (`ClassificationAdmission.hpp`, `CooperativeAcquisition.hpp`, `FruitPresenceTracker.hpp`, `OrangeSorter.hpp`) dipertahankan utuh (hash identik di `13-source-before.sha256` dan `13-source.sha256`).
- **Otorisasi & Persetujuan:** Otorisasi eksplisit Doni (`APPROVE STAGE 13 — NON-BLOCKING WIFI & NTP TIME SYNCHRONIZATION`) dengan basis `STD-DEV-01`, `STD-CAL-01`, `STD-DEPLOY-01`, `STD-TEST-01`–`08`, `STD-ARTIFACT-01`, tanpa perubahan schema CSV Stage 11 atau kontrak material Stage 10B/11/12.

---

## 3. Skills, Audit SDK & Rekonsiliasi Kontrak

### A. Skills yang Digunakan
- `using-superpowers` (native AGY, aturan routing & verifikasi)
- `test-driven-development` (native AGY, strict RED→GREEN untuk implementasi awal dan remediasi Pass-1)
- `systematic-debugging` (native AGY, investigasi dead-store elimination `-O1` pada mutasi `C-01` dan wraparound `syncSeq`)
- `requesting-code-review` & `receiving-code-review` (native AGY + subagent `research` read-only `8541c20d-be77-4675-a7ee-17f1ab482ee6` Pass 1 & Pass 2)
- `verification-before-completion` (native AGY, seluruh klaim didukung fresh output & exit code)

### B. Ringkasan Audit SDK Arduino-ESP32 (`4.30312.261116` / 3.3.12)
Inspeksi langsung terhadap source SDK terkunci (`cores/esp32/esp32-hal-time.c`, `libraries/WiFi/src/{WiFiSTA.cpp, WiFiGeneric.cpp, STA.cpp}`):
1. `getLocalTime(tm*, ms)` menggunakan `while (...) delay(10)` → **DILARANG**; Stage 13 menggunakan kalender sipil murni Howard Hinnant (zero heap, zero global `tzset()`, hasil identik x86_64 dan ESP32).
2. `WiFi.STA.begin()` (`waitStatusBits(..., 1000)`), `STAClass::connect()` saat masih associated (`disconnect(true, 1000)` dengan `delay(5)`), dan `WiFi.waitForConnectResult()` (`delay(100)`) bersifat blocking → cold init wajib berada di luar armed `≤ 4 ms` control loop, dan `NetworkTimeService` wajib memanggil `abortAttempt()` sebelum transisi ke backoff pada `MissingIp`/`LinkLost`.
3. `STAClass::_autoReconnect` default **`true`** → adapter ESP32 target wajib memanggil `WiFi.setAutoReconnect(false)` agar tidak terjadi reconnect storm tanpa backoff.
4. `configTime()` mengambil `LOCK_TCPIP_CORE()` → tidak diklaim `< 4,000 µs` tanpa pengukuran empiris di hardware ([`002-empirical-protocol.md`](002-empirical-protocol.md), prosedur `E13-01`–`E13-04`).

### C. Rekonsiliasi Penyesuaian Minor terhadap `001-plan.md` (Pasca Review Pass-1)
- Menambahkan buffer internal milik sendiri (`ssidBuf_[33]`, `passwordBuf_[65]`, `primaryServerBuf_[65]`, `backupServerBuf_[65]`, total 228 byte static/member, zero heap, dibersihkan pada `reset()`) dan normalisasi `nullptr` → `""` (`C-01`).
- Menambahkan `requestReconnect()` berpasangan dengan `requestDisconnect()` agar `requestDisconnect()` benar-benar mempertahankan `WifiState::Disconnected` melintasi `tick(true)` sampai pemanggilan eksplisit `requestReconnect()`/`begin()` (`I-03`).
- Memperluas `NtpTransportPort::pollUtcEpoch` dengan parameter `uint32_t& outRequestId` (simetris dengan `WifiTransportPort::pollStatus`) untuk penolakan langsung respons NTP dari request sebelumnya (`I-05`).
- Tidak ada perubahan pada Stage 10B `OrangeSorter`, Stage 11 CSV 24-kolom/`SortingEventRecord`, Stage 12 `SortingCounters`/`SortingOutcomePipeline`, `Display`, `CloudClient.hpp`, `SortingRecord.hpp`, `BlynkConfig.hpp`, `SystemConfig.hpp`, atau `main.cpp`.

---

## 4. Inventaris File Terdampak & File Sengaja Tidak Diubah

### File Baru / Diubah (7 file: 6 baru, 1 modifikasi 1 baris)
| Path | Jenis | Alasan |
|---|---|---|
| `code_hardware/include/cloud/NetworkTimeService.hpp` | Baru | Kontrak konfigurasi berbasis SSOT, 4 status jaringan/waktu terpisah (`wifiConnected`, `internetStatus`, `ntpSynchronized`/`wallClockValid`/`syncStale`, `blynkConnected = false`), port abstraksi non-blocking (`MonotonicClockPort`, `WifiTransportPort`, `NtpTransportPort`), `ResolvedTimestamp`, `StampedEventRecord`, dan deklarasi `NetworkTimeService`. |
| `code_hardware/src/cloud/NetworkTimeService.cpp` | Baru | Implementasi zero-heap, zero-exception, non-blocking WiFi & NTP FSM, kalender sipil portabel UTC & WIB UTC+7, holdover wall-clock, anti-backfill pre-sync, prevAnchor untuk koreksi jam, dan strict budget Option A (`≤ 4,000 µs`). |
| `code_hardware/test/native/test_network_time/Oracle.hpp` | Baru | `VirtualClock`, strict transport doubles (`FakeWifiTransport`, `FakeNtpTransport`), independent POSIX `gmtime_r` calendar oracle, independent iterative doubling backoff oracle, dan step-by-step `ReferenceNetworkTimeOracle`. |
| `code_hardware/test/native/test_network_time/Behavior.hpp` | Baru | 17 test perilaku, 384+112=496 kasus exhaustive Cartesian matrix, 2.000 langkah randomized fault-injection (`seed 0xEC010013`) terhadap oracle independen, regresi `C-01`/`I-01`–`I-07`/`M-01`–`M-03`, dan branch coverage. |
| `code_hardware/test/native/test_network_time/Integration.hpp` | Baru | 2 test integrasi dengan `OrangeSorter` Stage 10B + `SortingEventLogger` Stage 11 + `SortingOutcomePipeline` Stage 12 aktual (offline startup, online sync, delayed Serial TX retry menjaga `CycleOutcome::uptimeMs`, WiFi drop mid-`PositioningGuide`, reconnect + clock correction tanpa duplicate outcome, timing overrun non-interference). |
| `code_hardware/test/native/test_network_time/test_main.cpp` | Baru | Runner Unity untuk 19 test Stage 13. |
| `code_hardware/platformio.ini` | Modifikasi (baris 95) | Menambahkan `+<cloud/NetworkTimeService.cpp>` hanya pada `[env:native]` `build_src_filter`. Baris 1–90 (seluruh section ESP32 & dependency) **identik byte-per-byte** dengan `artifact/013-stage-12-counters/final/source/platformio.ini`. |

### File Sengaja Tidak Diubah
Seluruh 118 file source/test/script pre-Stage-13 di `code_hardware/` (terverifikasi 100% cocok terhadap `evidence/13-source-before.sha256`), `main.cpp` (`git diff HEAD == 0`), seluruh arsip final Stage 5–12 (`12/12` `SHA256SUMS` OK), BOM/GPIO/wiring, `simulasi_opengl/`, `skills-main/`, `superpowers-main/`, dan soal resmi DOCX. Tidak ada file `Secrets.hpp` maupun kredensial asli di repository/log/artifact.

---

## 5. Matriks Verifikasi Aktual & Pemisahan Jenis Bukti

### A. Ringkasan Gate & Jenis Bukti (Fresh Run Pasca-Remediasi)

| Jenis Bukti | Command Aktual | Exit | Hasil Terverifikasi | File Bukti |
|---|---|---|---|---|
| **TDD RED Awal** (Native) | `pio test -d code_hardware -e native -f native/test_network_time -v` (pada stub awal) | `1` | **10/10** behavioral FAIL (0 compile error) | [`evidence/13-tdd-red.txt`](evidence/13-tdd-red.txt) |
| **TDD RED Remediasi** (Native) | `pio test -d code_hardware -e native -f native/test_network_time -v` (sebelum fix Pass-1) | `1` | **7/7** tes regresi baru FAIL secara behavioral (`C-01`, `I-01`–`I-07`, `M-01`–`M-03`), 0 compile warning/error | [`evidence/13-review-red.txt`](evidence/13-review-red.txt) |
| **Stage 13 TDD GREEN** (Native) | `pio test -d code_hardware -e native -f native/test_network_time -v` | `0` | **19/19 PASS** (termasuk 496 kasus exhaustive Cartesian matrix + 2.000 langkah randomized oracle + 2 integrasi penuh Stage 10B–12), 0 warning | [`evidence/13-tdd-green.txt`](evidence/13-tdd-green.txt) |
| **Full Native Regression** | `pio test -d code_hardware -e native -v` | `0` | **251/251 PASS** lintas 15 suite (232 baseline + 19 Stage 13), 0 warning | [`evidence/13-native.txt`](evidence/13-native.txt) |
| **ASan + UBSan + `-Werror -Wshadow`** | `bash code_hardware/scripts/verify_native_sanitizers.sh -v` | `0` | **251/251 PASS**, 0 memory leak, 0 UB, 0 stack-use-after-return/scope (`C-01` teruji di luar scope) | [`evidence/13-sanitizer.txt`](evidence/13-sanitizer.txt) |
| **Targeted Mutation Testing** | `python3 artifact/014-stage-13-wifi-ntp/evidence/check-13-mutations.py` | `0` | **38/38** non-equivalent mutations detected (**0 survivors**; naik dari 22 → 38 mutan mencakup seluruh remediasi) | [`evidence/13-mutations.txt`](evidence/13-mutations.txt) |
| **ESP32 Target Compilation (10/10)** | `pio run -d code_hardware -e <env>` (`esp32doit-devkit-v1`, `smoke_01`–`08`, `timing_10a`) | `0` | **10/10 SUCCESS**, 0 project warnings (`RAM 7.2%`, `Flash 22.3%` pada produksi disarmed) | [`evidence/13-build.txt`](evidence/13-build.txt) |
| **ELF Symbol, Isolation, Hygiene & Archive Check** | Python + `xtensa-esp32-elf-{nm,readelf}` + `sha256sum -c` | `0` | `ZERO_PROJECT_WARNINGS`, `ZERO_HEAP_AND_ZERO_BLOCKING_SOURCE_OK`, `NO_SECRETS_TRACKED_OR_PRESENT_OK`, `DISARMED_ELF_ISOLATION_OK`, `ZERO_HEAP_AND_ZERO_EXCEPTIONS_OBJ_OK`, `ESP32_SECTIONS_EQUAL_12_FINAL=True`, `PRE_STAGE13_SOURCES_UNMODIFIED_OK`, **12/12** arsip `SHA256SUMS` OK | [`evidence/13-integrity.txt`](evidence/13-integrity.txt) |
| **Manifest SHA-256** | `sha256sum -c --quiet` | `0` | `13-source.sha256` **125/125 OK** · `13-evidence.sha256` **11/11 OK** (basename-relative) | [`evidence/13-source.sha256`](evidence/13-source.sha256) · [`evidence/13-evidence.sha256`](evidence/13-evidence.sha256) |
| **Wokwi Runtime** | — | — | **`NOT RUN`** (tidak dijalankan pada sesi lokal ini) | — |
| **Physical ESP32 Network & Timing Runtime** | — | — | **`PENDING_PHYSICAL_VALIDATION`** (gated oleh [`002-empirical-protocol.md`](002-empirical-protocol.md) `E13-01`–`E13-04`) | [`002-empirical-protocol.md`](002-empirical-protocol.md) |
| **Blynk Cloud Live Telemetry** | — | — | **`OUT OF SCOPE` (Stage 14)**; `blynkConnected` terkunci `false` di Stage 13 | — |

### B. Matriks 19 Test Stage 13 (`test_network_time`)
1. `test_config_validation_rejects_missing_placeholders_invalid_ranges_and_accepts_open_network` — validasi SSOT, placeholder, batas panjang/channel, open network (`Wokwi-GUEST`), budget Option A (`> 4,000 µs` ditolak), unbound ports.
2. `test_calendar_formatting_utc_and_wib_against_posix_oracle` — epoch valid `[2024, 2100)`, tahun kabisat & rollover tahun, UTC ISO-8601 & WIB UTC+7 / EST UTC-5 terhadap POSIX `gmtime_r` independen.
3. `test_wifi_initial_connect_ip_requirement_timeout_and_bounded_backoff` — connect awal, stale attempt ID, `Connected` tanpa IP (`0.0.0.0`), timeout + `abortAttempt`, bounded exponential backoff tanpa busy reconnect, pemisahan 4 status.
4. `test_ntp_unavailable_invalid_epoch_valid_sync_resync_and_clock_corrections` — WiFi connected + NTP timeout (`NtpUnreachable`), NTP backoff, invalid epoch (`0`, `2020`), valid sync, forward (`+45 s`) & backward (`-30 s`) clock correction, `prevAnchor`, dan immutability record yang sudah di-stamp.
5. `test_disconnect_holdover_sync_stale_uptime_fallback_and_anti_backfill` — startup offline (`UptimeOnly`), anti-backfill pasca sync pertama, WiFi putus menjaga `WallClockHoldover`, `SyncStale` setelah `maxSyncAgeMs`, stop NTP aktif saat WiFi putus di tengah `SyncRequested`, recovery pasca reconnect.
6. `test_monotonic_uint32_rollover_preserves_backoff_timeouts_and_wall_clock` — rollover `uint32_t` melintasi `0xFFFFFFFF -> 0x00000000` menjaga backoff, reconnect, dan holdover epoch eksak.
7. `test_timing_overrun_detection_and_allow_network_io_gating` — `allowNetworkIo == false` mengeluarkan nol panggilan transport, deteksi overrun `> 4,000 µs` pada WiFi & NTP, `requestDisconnect`, dan `reset`.
8. `test_fixed_seed_2000_step_randomized_fault_injection_against_reference_oracle` — 2.000 langkah fault injection (`seed 0xEC010013`) melintasi rollover, overrun, stale WiFi/NTP callbacks, reordered `syncSeq`, dan `requestDisconnect`/`requestReconnect`, diverifikasi **per langkah** pada 16 field status & exact POSIX timestamp terhadap `ReferenceNetworkTimeOracle`.
9. `test_exhaustive_small_domain_wifi_and_ntp_transition_matrices` — matriks Kartesius eksaustif **384 kasus WiFi** (`4 states × 6 transport × 2 IP × 2 allowIo × 2 boundary × 2 stale`) + **112 kasus NTP** (`4 states × 2 wifiConnected × 2 allowIo × 7 outcomes`) = **496 transisi** terhadap oracle independen.
10. `test_integration_offline_sync_disconnect_reconnect_with_real_sorter_and_pipeline` — 5 siklus sortir penuh bersama `OrangeSorter` Stage 10B + `SortingEventLogger` Stage 11 + `SortingOutcomePipeline` Stage 12 (offline startup, online sync, anti-backfill, Serial TX penuh 2 s tetap memakai `CycleOutcome::uptimeMs`, WiFi putus di tengah `PositioningGuide`, reconnect + clock correction, 0 duplicate outcome, 5 baris CSV 24-kolom valid, invariant non-interference servo/classifier/counter).
11. `test_integration_network_timing_overrun_preserves_pipeline_and_counters` — overrun transport `5,500 µs` tidak merusak counter maupun logger Stage 11/12.
12. `test_remediation_c01_owned_config_strings_and_null_normalization` — bukti anti-DSE mutasi buffer pemanggil, out-of-scope stack frame (ASan/UBSan), dan normalisasi `nullptr` → `""`.
13. `test_remediation_i01_i02_live_sync_status_and_holdover_when_stale_or_unreachable` — `isNtpSynchronized() == status().ntpSynchronized` tanpa `tick()` dan `WallClockHoldover` saat `syncStale` walau WiFi tersambung.
14. `test_remediation_i03_request_disconnect_holds_disconnected_across_ticks` — `requestDisconnect()` menahan `Disconnected` melintasi 5× `tick(true)`, mereset kegagalan, lalu `requestReconnect()` menyambung kembali.
15. `test_remediation_i04_transport_teardown_on_missing_ip_ntp_success_and_reset` — 1:1 `startSync`/`stopSync` saat NTP sukses, `abortAttempt()` saat `Connected -> MissingIp`, serta teardown bersih saat `reset()`.
16. `test_remediation_i05_i06_reordered_ntp_seq_and_stale_connected_poll_skip_ntp` — stale `Connected` poll melompati `stepNtp()`, penolakan `syncSeq` mundur & `requestId` mismatch, serta penerimaan wraparound maju `0xFFFFFFFD -> 0xFFFFFFFE -> 1`.
17. `test_remediation_i07_clock_regression_does_not_underflow_timeout_or_backoff` — regresi clock 1 ms tidak memicu timeout/bypass palsu di `Connecting`, `BackoffWait`, `SyncRequested`, maupun staleness `status()`.
18. `test_remediation_m01_m02_m03_ntp_failure_reset_timezone_and_hostname_whitespace` — reset `consecutiveNtpFailures` saat WiFi reconnect, validasi `TimezoneConfig` pada `formatLocalIso()`, penolakan spasi di hostname NTP.
19. `test_branch_coverage_defaults_dst_mid_tick_budget_multi_ntp_backoff_and_timestamp_edges` — default SSOT `NetworkTimeConfig{}`, tabel emas backoff (hingga `UINT32_MAX`), DST `+3600` & batas invalid, `midElapsedUs > 4,000 µs` melewati `stepNtp()`, `LinkLost`/`ConnectFailed` di `Connecting`, multi-failure NTP backoff (2s/4s/8s cap), event pre-`begin()`/pre-`prevAnchor`/epoch `>= 2100`/future `uptimeMs`/clock glitch, dan teardown re-entrant `begin()`.

### C. Analisis Mutation Testing (`38/38` Detected, 0 Survivors)
- Putaran awal (pre-review) mendeteksi `22/22` mutan.
- Setelah remediasi Pass-1, suite mutasi diperluas menjadi **38 mutan** (`check-13-mutations.py`), mencakup seluruh perbaikan `C-01`, `I-01`–`I-08`, dan `M-01`–`M-03`.
- Pada uji pertama perluasan (`35/37`), dua mutan sempat bertahan:
  - `#23` (`C-01` menghapus repoint `ssidBuf_`): tertangkap bahwa `strcpy` di akhir blok stack di-DSE oleh `g++ -O1` → tes diperkuat dengan buffer hidup yang dibaca sesudah `tick()` + helper frame terpisah untuk ASan.
  - `#22` (`updateStaleFlag` `status_.syncStale = false`): karena `isNtpSynchronized()` kini delegasi ke `status()` yang menghitung live `snap.syncStale`, ditambahkan uji regresi clock sebelum `status()` dan mutan terpisah `#22b` pada `snap.syncStale`.
- Hasil final: **`38/38` non-equivalent mutations detected, `EXIT=0`**.

---

## 6. Hasil Independent Code Review (Read-Only Subagent `8541c20d-be77-4675-a7ee-17f1ab482ee6`)

### Pass 1 (`NEEDS REMEDIATION`)
Menemukan **1 Critical** (`C-01`), **8 Important** (`I-01`–`I-08`), dan **5 Minor** (`M-01`–`M-05`):
- `C-01`: Pointer mentah `const char*` pada `config_` berisiko use-after-free/TOCTOU & meneruskan `nullptr`. → **FIXED** (buffer tetap 228 B milik sendiri + scrub di `reset()` + normalisasi `""`).
- `I-01`: `isNtpSynchronized()` bisa berbeda dari `status().ntpSynchronized` antar-`tick()`. → **FIXED** (delegasi ke `status().ntpSynchronized`).
- `I-02`: `resolveEventTimestamp()` masih menandai `WallClockUtcSynced` saat `syncStale`/`NtpUnreachable`. → **FIXED** (wajib `wifiConnected && !syncStale && NtpReachable`).
- `I-03`: `requestDisconnect()` langsung reconnect di `tick(true)` berikutnya. → **FIXED** (`autoConnectEnabled_` + `requestReconnect()` + reset failure counters).
- `I-04`: Kebocoran teardown transport pada `MissingIp`/`LinkLost`, NTP sukses, dan `reset()`/`begin()`. → **FIXED** (pairing 1:1 `abortAttempt`/`stopSync`).
- `I-05`: `syncSeq` mundur masih diterima & tidak ada verifikasi `requestId` NTP. → **FIXED** (`outRequestId` + monotonic wraparound guard `> kHalfU32`).
- `I-06`: Stale `Connected` poll masih memanggil `stepNtp()`. → **FIXED** (`break;`).
- `I-07`: Timer backoff/timeout masih memakai `uint32_t nowMs` mentah. → **FIXED** (seluruh 4 timer berbasis `uint64_t monotonicAccumMs_`).
- `I-08`: Belum ada matriks Kartesius eksaustif, oracle langkah-demi-langkah pada 2.000 langkah acak, dan beberapa branch belum diuji. → **FIXED** (496 kasus eksaustif + `ReferenceNetworkTimeOracle` + 19 test + 38 mutan).
- `M-01`–`M-05`: Reset `consecutiveNtpFailures` saat reconnect, helper bersama `isValidTimezoneConfig`, penolakan spasi pada hostname NTP, clean month arithmetic + `static_assert` + hapus akumulator duplikat, dan iterative doubling oracle. → **ALL FIXED**.

### Pass 2 (`READY FOR LOCAL REVIEW`)
Verifikasi independen langsung di disk atas seluruh 14 temuan Pass 1, simbol `.o`/`firmware.elf`, dan manifest SHA-256:
- **Critical:** `0`
- **Important:** `0`
- **Minor:** `1` catatan format non-blocking (`P2-M01`: path pada `13-evidence.sha256` awalnya repo-root-relative; langsung dinormalisasi ke basename-relative agar identik dengan konvensi `12-evidence.sha256` dan diverifikasi `11/11 OK`).
- **Verdict:** **`READY FOR LOCAL REVIEW`**.

---

## 7. Risiko, Keterbatasan, Open Integration Requirement & Rollback Aman

1. **ESP32 Network Timing Gate (`OPEN`):** Pengukuran aktual `WiFi.mode()`, `esp_wifi_connect()`, `WiFi.localIP()`, dan `configTime()` (`LOCK_TCPIP_CORE()`) di ESP32 belum dilakukan; wajib memenuhi protokol [`002-empirical-protocol.md`](002-empirical-protocol.md) (`E13-01`–`E13-04`) sebelum arming produksi.
2. **Wokwi & Physical Runtime (`NOT RUN` / `PENDING_PHYSICAL_VALIDATION`):** Seluruh pengujian saat ini berupa kompilasi target ESP32 dan simulasi native/oracle; tidak boleh diklaim sebagai verifikasi WiFi/NTP fisik.
3. **Open Integration Requirement (Dari Stage 12 — Tetap Terbuka):** Full OLED refresh (`~92 ms`) saat ini dilarang di armed `Idle` dan seluruh fase aktif (`Display.hpp`/Stage 12); pembaruan OLED selama operasi normal wajib diselesaikan tanpa melanggar Option A sebelum full-system acceptance.
4. **Batasan Scope:** Stage 13 **belum** mengimplementasikan Blynk Cloud (`V0–V14`, Stage 14) maupun offline persistent queue (Stage 15).
5. **Rollback Aman:** Karena Stage 13 terisolasi penuh pada 6 file baru + 1 baris `[env:native]` di `platformio.ini`, rollback cukup menghapus 6 file Stage 13 tersebut dan menghapus token `+<cloud/NetworkTimeService.cpp>` dari baris 95 `code_hardware/platformio.ini` tanpa menyentuh file Stage 0–12 mana pun (dengan persetujuan Doni).

---

## 8. Handoff & Langkah Berikutnya

- **Status Saat Ini:**
  - Stage 12: **`LOCAL ACCEPTED AND ARCHIVED`** (`artifact/013-stage-12-counters/final/`).
  - Stage 13: **`READY FOR LOCAL REVIEW`** (arsip `artifact/014-stage-13-wifi-ntp/final/` **sengaja belum dibuat** sebelum acceptance eksplisit Doni).
- **Usulan Tepat Satu Langkah Berikutnya:**
  - Menunggu review dan keputusan eksplisit Doni atas Stage 13 (`ACCEPT STAGE 13 LOCAL IMPLEMENTATION AND VERIFICATION`), dilanjutkan pengarsipan `artifact/014-stage-13-wifi-ntp/final/` sesuai `STD-ARTIFACT-01`, lalu **Stage 14 — Blynk Cloud Integration (`V0–V14`)**.
- **File Wajib Dibaca Agent Penerus:**
  - [`artifact/README.md`](../README.md)
  - [`artifact/014-stage-13-wifi-ntp/001-plan.md`](001-plan.md)
  - [`artifact/014-stage-13-wifi-ntp/002-empirical-protocol.md`](002-empirical-protocol.md)
  - [`artifact/014-stage-13-wifi-ntp/003-local-implementation-and-review.md`](003-local-implementation-and-review.md)
  - [`code_hardware/include/cloud/NetworkTimeService.hpp`](../../code_hardware/include/cloud/NetworkTimeService.hpp)
  - [`code_hardware/src/cloud/NetworkTimeService.cpp`](../../code_hardware/src/cloud/NetworkTimeService.cpp)
  - [`code_hardware/include/cloud/CloudClient.hpp`](../../code_hardware/include/cloud/CloudClient.hpp)
  - [`code_hardware/include/config/BlynkConfig.hpp`](../../code_hardware/include/config/BlynkConfig.hpp)
