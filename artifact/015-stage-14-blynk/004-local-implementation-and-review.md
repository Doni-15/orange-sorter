# Stage 14 — Blynk Cloud Integration (`V0–V14` & Remote Auto-Mode Safety): Local Implementation, Remediation & Independent Review Report

## 1. Metadata & Status

- **Waktu selesai:** `2026-12-13T23:14:00+07:00` (WIB)
- **Agent / Runtime:** Antigravity CLI (`agy`) · Native inline execution + independent read-only `research` subagent (`c85fefee-48f4-45dc-ab4d-86ef0d3ca6ac`)
- **Stage & Jenis Pekerjaan:** Stage 14 — Blynk Cloud Integration (`V0–V14` telemetry, connection management, rate-limited batch publishing, single outcome ownership, Stage 15 handover contract, remote `V4` auto-mode safety)
- **Status Lokal:** **`READY FOR LOCAL REVIEW`** (menunggu acceptance eksplisit Doni sebelum arsip `artifact/015-stage-14-blynk/final/` dibuat)
- **Status Stage 14 Keseluruhan:** `PARTIAL` (kompilasi adapter vendor `BlynkSimpleEsp32*.h`, Wokwi runtime, pengukuran timing ESP32 fisik, dan live Blynk Cloud tetap `NOT RUN` / `PENDING_PHYSICAL_VALIDATION` sesuai [`003-empirical-protocol.md`](003-empirical-protocol.md))
- **Status Gate Proyek:** Production timing gate **`OPEN`** · Production firmware **`DISARMED`**

---

## 2. Baseline & Konteks Working Tree

- **Repository:** `Doni-15/orange-sorter`
- **Branch:** `master`
- **HEAD:** `89e05c1a25a2f7be879b9d2321c39224c37d5be2`
- **Checkpoint Sebelum Stage 14:** Stage 0–9, 10A, 10B (`10b/final/`), Stage 11 (`012-stage-11-event-logging/final/`), Stage 12 (`013-stage-12-counters/final/`), dan **Stage 13 (`014-stage-13-wifi-ntp/final/`)** seluruhnya **`LOCAL ACCEPTED AND ARCHIVED`**.
- **Otorisasi:** Otorisasi eksplisit Doni (`ACCEPT STAGE 13 LOCAL IMPLEMENTATION AND VERIFICATION.` & `APPROVE STAGE 14 — BLYNK CLOUD INTEGRATION.`) berbasis `STD-DEV-01`, `STD-CAL-01`, `STD-DEPLOY-01`, `STD-TEST-01`–`08`, `STD-ARTIFACT-01`.

---

## 3. Skills, Audit `Blynk@1.4.0` & Audit Kompilasi ESP32 Stage 11–14

### A. Skills yang Digunakan
- `using-superpowers`, `test-driven-development`, `systematic-debugging`, `requesting-code-review`, `receiving-code-review`, `verification-before-completion` (native AGY + subagent `research` read-only `c85fefee-48f4-45dc-ab4d-86ef0d3ca6ac`).

### B. Ringkasan Audit Library Terkunci `blynkkk/Blynk@1.4.0`
Inspeksi langsung terhadap source library di `code_hardware/.pio/libdeps/esp32doit-devkit-v1/Blynk/src/`:
1. `Blynk.begin()` (`BlynkSimpleEsp32.h:36-47, 71-80`; `BlynkSimpleEsp32_SSL.h:65-76, 104-114`) dan `Blynk.connect()` (`BlynkProtocol.h:50-60`) mengandung **blocking loop** (`delay(500)` tak terbatas / `18,000 ms`) → **DILARANG** pada runtime non-blocking.
2. `Blynk.run()` (`BlynkProtocol.h:148-235`) memanggil `conn.connect()` sinkron (DNS + TCP hingga `6–12 s`, TLS handshake hingga `30 s` pada `BlynkSimpleEsp32_SSL.h:40`) serta `client->readBytes()` hingga `6 s`, dan mengalokasikan `malloc(64)` pada `BLYNK_CMD_REDIRECT`.
3. `Blynk.virtualWrite()` → `sendCmd()` (`BlynkProtocol.h:453-468`, `BlynkConfig.h:43, 53`):
   - `BLYNK_MSG_LIMIT = 15` (`~67 ms`): pemanggilan beruntun memicu **blocking spin-wait** (`~850–930 ms` untuk batch 14 pin). Stage 14 menegakkan **`minWriteIntervalMs >= 100 ms`** (`<= 10 msg/s`), **`maxWritesPerTick == 1`**, dan **tidak menulis pada tick yang sama saat menerima perintah masuk** (`M-03`, melindungi terhadap `BlynkMax(lastActivityOut, lastActivityIn)`).
   - `BLYNK_MAX_SENDBYTES = 128 B`: payload teks `V11` Terminal Event Log dibatasi ketat **`<= 116 B`** (worst-case aktual `102 B`) agar bebas silent truncation.
   - `virtualWrite()` mengembalikan `void` tanpa ACK cloud → Stage 14 memisahkan tegas `submittedWriteCount`/`submittedEventCount` dari `deliveryConfirmationSupported = false` / `confirmedDeliveryCount = 0`.

### C. Audit Integritas Kompilasi Target ESP32 Stage 11–14 (§11)
- **Native verification:** 16 suite host x86_64 (**269/269 PASS** termasuk ASan/UBSan).
- **ESP32 Xtensa compilation (`xtensa-esp32-elf-g++`) atas modul Stage 11–14:** Karena `[env:esp32doit-devkit-v1]` memakai `build_src_filter = +<*>`, kelima modul Stage 11–14 **benar-benar dikompilasi** ke objek ELF Xtensa:
  - Stage 11: `SortingEventLogger.cpp.o` (`defined_T=24`)
  - Stage 12: `SortingCounters.cpp.o` (`defined_T=5`), `SortingOutcomePipeline.cpp.o` (`defined_T=9`)
  - Stage 13: `NetworkTimeService.cpp.o` (`defined_T=25`)
  - Stage 14: `CloudClient.cpp.o` (`defined_T=55`, `sizeof(CloudClient)=2,776 B`, `MAX_XTENSA_STACK_FRAME_BYTES=576 B`, `ZERO_HEAP_AND_ZERO_EXCEPTIONS_OBJ_OK`)
- **Isolasi Disarmed `firmware.elf`:** `main.cpp == HEAD (0)`; `--gc-sections` mengeluarkan seluruh simbol Stage 10–14 (`DISARMED_ELF_ISOLATION_OK`).
- **Kesenjangan yang Dicatat Jujur (Adapter Vendor `BlynkSimpleEsp32*.h`):** Belum ada environment ESP32 yang melakukan `#include <BlynkSimpleEsp32.h>` / `<BlynkSimpleEsp32_SSL.h>` (`0` include di seluruh repo). Solusi minimal yang diusulkan sebelum integrasi hardware (tanpa mengubah komposisi produksi): menambahkan satu fixture compile-only terisolasi (`test/hardware/timing_14_blynk.cpp` + `[env:timing_14_blynk]` dengan `NO_GLOBAL_BLYNK`) bila disetujui Doni pada tahap bench/integrasi.
- **Actual ESP32 runtime & Live Blynk Cloud:** **`NOT RUN` / `PENDING_PHYSICAL_VALIDATION`** ([`003-empirical-protocol.md`](003-empirical-protocol.md)).

---

## 4. Inventaris File Terdampak & Sengaja Tidak Diubah

### File Diubah / Baru (7 file: 2 diubah, 5 baru)
| Path | Jenis | Alasan |
|---|---|---|
| `code_hardware/include/cloud/CloudClient.hpp` | Diubah | Mempertahankan kontrak Phase 0 (`ConnectionState`, `CloudError 0..4`, default ctor, `begin()`, `tick(uint32_t)`, `publishRecord`, `enqueueOfflineRecord`, `isAutoModeEnabled`, `connectionState`, `isOnline`, `isTimeSynced`) dan menambahkan kontrak penuh Stage 14 (`CloudClientConfig`, `LocalSafetyGates`, `BlynkTransportPort`, `BlynkStatusSnapshot`, `PendingCloudEvent`, `observePipeline`, `submitCycleEvent`, `takePendingEventForStage15Handover`, `submitHandoverReplayEvent`, `computeSorterPermission`). |
| `code_hardware/src/cloud/CloudClient.cpp` | Baru | Implementasi zero-heap, zero-exception, non-blocking Blynk Cloud client (`V0–V14`), buffer kredensial/host milik sendiri di-scrub di `reset()`, live status-sync on-the-fly & live-pin refresh (`C-01`), per-session commandSeq reset (`C-02`), stack-ringan (`I-01`), Stage 15 handover replay (`I-02`), bounded timestamp provenance (`I-04`), deferred abort saat `allowNetworkIo == false` (`M-02`), same-tick command/write flood guard (`M-03`), dan Option A `≤ 4,000 µs`. |
| `code_hardware/test/native/test_cloud_client/Oracle.hpp` | Baru | `FakeBlynkTransport`, independent `V0–V14` mapping oracle (`assertBatchMatchesIndependentOracle`), dan step-by-step `ReferenceBlynkOracle` (melacak 16 field + `abortCalls`). |
| `code_hardware/test/native/test_cloud_client/Behavior.hpp` | Baru | 16 test perilaku/keamanan/remediasi, 320+128=448 kasus exhaustive Cartesian, dan 2.000 langkah randomized fault-injection (`seed 0xEC010014`). |
| `code_hardware/test/native/test_cloud_client/Integration.hpp` | Baru | 2 test integrasi penuh Stage 10B `OrangeSorter` + Stage 11 `SortingEventLogger` + Stage 12 `SortingOutcomePipeline` + Stage 13 `NetworkTimeService` + Stage 14 `CloudClient` (termasuk `V4=0` -> `SystemState::Fault`, Phase 0 compat, dan FIFO handover replay Stage 15). |
| `code_hardware/test/native/test_cloud_client/test_main.cpp` | Baru | Runner Unity untuk 18 test Stage 14. |
| `code_hardware/platformio.ini` | Modifikasi (baris 95) | Menambahkan `+<cloud/CloudClient.cpp>` hanya pada `[env:native]` `build_src_filter`. Baris `1–90` (seluruh section ESP32 & dependency) identik byte-per-byte dengan `artifact/014-stage-13-wifi-ntp/final/source/platformio.ini`. |

### File Sengaja Tidak Diubah
Seluruh 123 file source/test/script pre-Stage-14 lainnya di `code_hardware/` (terverifikasi 100% cocok terhadap `evidence/14-source-before.sha256`), `main.cpp` (`git diff HEAD == 0`), seluruh **13/13** arsip final Stage 5–13 (`SHA256SUMS` OK), BOM 19/19, GPIO/wiring, `simulasi_opengl/`, `skills-main/`, `superpowers-main/`, dan soal resmi DOCX. Zero `Secrets.hpp` atau token asli.

---

## 5. Matriks Verifikasi Aktual & Pemisahan Jenis Bukti

### A. Ringkasan Gate Fresh (Pasca-Remediasi Pass-1)

| Jenis Bukti | Command Aktual | Exit | Hasil Terverifikasi | File Bukti |
|---|---|---|---|---|
| **TDD RED Awal** (Native) | `pio test -d code_hardware -e native -f native/test_cloud_client -v` (stub awal) | `1` | **11/11** behavioral FAIL (catatan transparan `M-06`: Unity `longjmp` melewati destructor C++ pada stub RED sehingga proses berakhir SIGSEGV setelah seluruh 11 FAIL tercetak; seluruh GREEN/native/ASan-UBSan bersih 0 error) | [`evidence/14-tdd-red.txt`](evidence/14-tdd-red.txt) |
| **TDD RED Remediasi** (Native) | `pio test -d code_hardware -e native -f native/test_cloud_client -v` (sebelum fix Pass-1) | `1` | **5/5** tes regresi Pass-1 FAIL secara behavioral (`C-01`, `C-02`, `I-03`, `I-04`, `M-02`/`M-03`/`M-05`), 0 compile warning/error | [`evidence/14-review-red.txt`](evidence/14-review-red.txt) |
| **Stage 14 TDD GREEN** (Native) | `pio test -d code_hardware -e native -f native/test_cloud_client -v` | `0` | **18/18 PASS** (448 exhaustive Cartesian + 2.000-step oracle + 2 full Stage 10B–14 integrations), 0 warning | [`evidence/14-tdd-green.txt`](evidence/14-tdd-green.txt) |
| **Full Native Regression** | `pio test -d code_hardware -e native -v` | `0` | **269/269 PASS** lintas 16 suite (251 baseline + 18 Stage 14), 0 warning | [`evidence/14-native.txt`](evidence/14-native.txt) |
| **ASan + UBSan + `-Werror -Wshadow`** | `bash code_hardware/scripts/verify_native_sanitizers.sh -v` | `0` | **269/269 PASS**, 0 leak, 0 UB (termasuk uji stack frame `C-01` & buffer non-NUL 24-byte `I-04`) | [`evidence/14-sanitizer.txt`](evidence/14-sanitizer.txt) |
| **Targeted Mutation Testing** | `python3 artifact/015-stage-14-blynk/evidence/check-14-mutations.py` | `0` | **46/46** non-equivalent mutations detected (**0 survivors**; naik dari 33 → 46 mutan mencakup seluruh remediasi) | [`evidence/14-mutations.txt`](evidence/14-mutations.txt) |
| **ESP32 Target Compilation (10/10)** | `pio run -d code_hardware -e <env>` (`esp32doit-devkit-v1`, `smoke_01`–`08`, `timing_10a`) | `0` | **10/10 SUCCESS**, 0 project warnings, 5/5 objek `.o` Stage 11–14 terkompilasi | [`evidence/14-build.txt`](evidence/14-build.txt) |
| **ELF Symbol, Stack Frame, Isolation & Archives** | Python + `xtensa-esp32-elf-{nm,readelf,objdump}` + `sha256sum -c` | `0` | `ZERO_PROJECT_WARNINGS`, `ZERO_HEAP_AND_ZERO_BLOCKING_SOURCE_OK`, `NO_SECRETS_TRACKED_OR_PRESENT_OK`, `ZERO_HEAP_AND_ZERO_EXCEPTIONS_OBJ_OK`, `MAX_XTENSA_STACK_FRAME_BYTES=576`, `DISARMED_ELF_ISOLATION_OK`, `ESP32_SECTIONS_EQUAL_13_FINAL=True`, `PRE_STAGE14_SOURCES_UNMODIFIED_OK`, **13/13** arsip `ARCHIVE_OK` | [`evidence/14-integrity.txt`](evidence/14-integrity.txt) |
| **Manifest SHA-256** | `sha256sum -c --quiet` | `0` | `14-source.sha256` **130/130 OK** · `14-evidence.sha256` **11/11 OK** (basename-relative) | [`evidence/14-source.sha256`](evidence/14-source.sha256) · [`evidence/14-evidence.sha256`](evidence/14-evidence.sha256) |
| **Wokwi Runtime** | — | — | **`NOT RUN`** | — |
| **Physical ESP32 / Live Blynk Cloud** | — | — | **`PENDING_PHYSICAL_VALIDATION`** (`E14-01`–`E14-05`) | [`003-empirical-protocol.md`](003-empirical-protocol.md) |

### B. Matriks 18 Test Stage 14 (`test_cloud_client`)
1. `test_config_validation_ssot_defaults_placeholders_and_owned_credential_buffers` — SSOT defaults, placeholder/whitespace/control rejection, flood guard `< 100 ms` / `> 1 write/tick`, Option A `> 4,000 µs`, anti-DSE & ASan stack-frame owned credential buffers.
2. `test_v0_to_v14_independent_mapping_oracle_all_9_combinations_and_absent_invalid_fields` — 9 kombinasi `(Maturity × Size)` + `Matang+Kecil -> W3 Ekonomis`, absent RGB/size dihilangkan (bukan `0`), Fault sebelum/sesudah exit, NaN/Inf/`>150 mm`/counter overflow/invalid enum ditolak, `V10` commanded-only, `V11 <= 116 B` selalu terakhir, `buildStatusSyncBatch` single-source counters.
3. `test_connection_lifecycle_wifi_dependency_auth_fail_timeout_backoff_and_teardown` — `WaitingForWifi`, `wifiConnected != blynkConnected`, stale `attemptId`, `ConnectTimeout`, `ConnectFailed` backoff, `InvalidToken -> AuthFailed` (hentikan retry storm), `requestReconnect()`, `requestDisconnect()` hold, `reset()` teardown.
4. `test_rate_limiting_mid_batch_disconnect_partial_write_retry_and_delivery_honesty` — `>= 100 ms` spacing, `1 write/tick`, kegagalan tulis di tengah batch menjaga event pending & tidak menduplikasi `V11` pasca reconnect, `submitted != confirmedDelivery`.
5. `test_pending_event_anti_overwrite_duplicate_rejection_and_stage15_handover` — `updateLiveStatus` tidak menimpa event pending, event #2 menghasilkan `PendingEventBusy`, handover Stage 15, penolakan duplicate/reordered `cycleId`, `enqueueOfflineRecord -> DeferredToStage15`.
6. `test_remote_v4_auto_mode_safety_all_local_gates_retained_and_stale_commands` — fail-closed disarmed, `V4=0` pause fail-safe, penolakan retained `V4=1`, wrong `sessionId`, replayed `commandSeq`, invalid pin/value, serta uji individual seluruh 10 gerbang lokal.
7. `test_monotonic_rollover_clock_regression_timing_overrun_and_allow_io_gating` — `allowNetworkIo == false`, overrun `> 4,000 µs`, regresi clock 1 ms, rollover `uint32_t`, stale `Connected` poll & `midElapsedUs` guard.
8. `test_exhaustive_small_domain_blynk_connection_and_v4_safety_matrices` — **320** transisi Kartesius koneksi Blynk (termasuk `abortCalls` oracle) + **128** kombinasi bitmask gerbang keamanan `V4` = **448 kasus**.
9. `test_fixed_seed_2000_step_randomized_fault_injection_against_reference_oracle` — **2.000 langkah** (`seed 0xEC010014`) melintasi rollover, fault, overrun, stale callback, perintah `V4`, dan `requestDisconnect`/`requestReconnect`, diverifikasi per langkah pada 16 field + `abortCalls` terhadap `ReferenceBlynkOracle`.
10. `test_integration_full_stage10b_to_14_pipeline_online_offline_reconnect_and_v4_safety` — Integrasi penuh Stage 10B→14: 0 competing `takeOutcome()`, offline sorting 100%, online sync + `V0–V14` parity dengan OLED/Serial, mid-cycle disconnect, `V4=0` → `OrangeSorter` `SystemState::Fault` (Stage 10B stop contract), retained/disarmed `V4=1` ditolak, live armed `V4=1` clear pause.
11. `test_integration_phase0_compatibility_and_offline_burst_stage15_handover` — Default-constructed `CloudClient` fail-closed + ekstraksi & FIFO replay 2 buah offline via `submitHandoverReplayEvent()`.
12. `test_remediation_c01_live_status_and_counters_never_clobbered_by_stale_batches` — Proof A (offline event + fault/counter advance + reconnect), Proof B (`V4=0` mid-statusSync), Proof C (steady-state `V4=0`/`V4=1` resync).
13. `test_remediation_c02_reconnect_new_session_accepts_v4_emergency_stop_seq_1` — Emergency `V4=0` `commandSeq=1` di Session 2 diterima langsung.
14. `test_remediation_i03_reset_session_clears_stale_counters_and_resyncs_zero` — `resetSession()` membersihkan counter lama & sinkronisasi `0` saat connected.
15. `test_remediation_i04_bounded_timestamp_validation_and_observe_pipeline_guard` — Newline injection, non-NUL 24-byte `localIso`, `eventUptimeMs` mismatch, public `formatBlynkEventLogLine`, dan `observePipeline` invalid state.
16. `test_remediation_m02_m03_m05_strict_no_io_same_tick_cmd_guard_and_backoff_clear` — Strict zero-IO saat `allowNetworkIo==false` (deferred abort), same-tick cmd/write flood guard, clear `currentBackoffMs` pada `BackoffWait -> WaitingForWifi`, dan `requestReconnect()` membangunkan `BackoffWait`.
17. `test_remediation_i02_stage15_handover_replay_and_duplicate_protection` — Replay FIFO Stage 15 + penolakan duplicate replay atas `cycleId` yang sudah tersubmit.
18. `test_remediation_m01_m04_branch_coverage_aborts_rejected_holdover_and_cmd_wraparound` — Overlong config/`> kHalfU32`, `CycleDisposition::Rejected` (`REJ:CLS`), `WallClockHoldover`, `CMD S1:OPENED` & `->W3` konsisten, connected `updateLiveStatus()`, second `midElapsedUs` guard (`pollCmdCostUs=4050`), `commandSeq==0` & wraparound `0xFFFFFFFE->1`, dan re-entrant `begin()` abort.

### C. Analisis Mutation Testing (`46/46` Detected, 0 Survivors)
- Putaran awal mendeteksi `33/33` mutan (setelah memfaktorkan `isValidBlynkDiameterMm()` dan `recordSubmittedWrite()` serta menambahkan assert eksplisit `buildStatusSyncBatch`).
- Pasca remediasi Pass-1, suite diperluas menjadi **46 mutan** mencakup `C-01`, `C-02`, `I-02`, `I-03`, `I-04`, `M-01`, `M-02`, `M-03`, dan `M-05`. Satu mutan sempat bertahan pada putaran pertama (`#35`: `C-01b` saat `statusSyncPending == false`) → ditambahkan Proof C steady-state `V4=0` → hasil final **`46/46` non-equivalent mutations detected (`EXIT=0`)**.

---

## 6. Hasil Independent Code Review (Subagent Read-Only `c85fefee-48f4-45dc-ab4d-86ef0d3ca6ac`)

- **Pass 1 (`NEEDS REMEDIATION`):** Menemukan **2 Critical** (`C-01` stale `eventBatch_`/`statusSyncBatch_` menimpa `V7/V14/V8..V3`; `C-02` `commandSeq` tidak direset saat sesi baru menolak emergency `V4=0`), **4 Important** (`I-01` stack `3,424 B` & RAM `4,688 B` pada Xtensa; `I-02` deadlock replay handover Stage 15; `I-03` `resetSession()` menyisakan counter lama; `I-04` unbounded `strlen(localIso)` & validasi `observePipeline()`), serta **6 Minor** (`M-01`–`M-06`).
- **Remediasi TDD RED→GREEN:** Seluruh 12 temuan diremediasi via TDD RED (`14-review-red.txt` 5/5 FAIL) → GREEN (`14-tdd-green.txt` 18/18 PASS) + 46/46 mutan. Ukuran `CloudClient` turun **4,688 B → 2,776 B** (-41% RAM) dan stack frame puncak Xtensa turun **2,304 B → 576 B** (call chain **3,424 B → 1,344 B**, -61%).
- **Pass 2 (`READY FOR LOCAL REVIEW`):** Verifikasi ulang langsung di disk + `xtensa-esp32-elf-{nm,readelf,objdump}` + manifest SHA-256 → **0 Critical · 0 Important · 0 Minor**.

---

## 7. Risiko, Keterbatasan, Prasyarat Stage 15 & Rollback Aman

1. **Batas Delivery Sebelum Stage 15:** Stage 14 hanya menyimpan **1 slot pending per-fruit event** di RAM (tidak pernah menimpa diam-diam; mengembalikan `PendingEventBusy` bila penuh). **Prasyarat Integrasi Stage 15 (Catatan Pass-2):** Karena `submitHandoverReplayEvent()` menegakkan proteksi duplikat zero-heap O(1) melalui `lastSubmittedCycleId` monotonik, ring buffer FIFO Stage 15 wajib me-replay event offline secara berurutan menaik (`cycleId` terkecil lebih dulu) sebelum mengirimkan event live baru yang lebih baru.
2. **ESP32 Blynk Timing & Vendor Adapter Gate (`OPEN`):** `BlynkSimpleEsp32*.h` belum dikompilasi maupun diukur pada ESP32 fisik; koneksi TCP/TLS (`6–30 s`) berpotensi melampaui Option A (`≤ 4,000 µs`) dan wajib dikualifikasi melalui [`003-empirical-protocol.md`](003-empirical-protocol.md) sebelum arming produksi.
3. **Panduan Dashboard Pre-Deployment:** Tersedia di [`002-dashboard-configuration-guide.md`](002-dashboard-configuration-guide.md); belum ada akun/device live maupun screenshot buatan.
4. **Open Integration Requirement (Dari Stage 12 — Tetap Terbuka):** Full OLED refresh (`~92 ms`) tetap dilarang di armed `Idle` dan seluruh fase aktif; pembaruan OLED selama operasi normal wajib diselesaikan tanpa melanggar Option A sebelum full-system acceptance.
5. **Rollback Aman:** Stage 14 terisolasi penuh pada `CloudClient.{hpp,cpp}`, `test_cloud_client/*`, dan 1 token pada baris 95 `platformio.ini` (dapat dikembalikan tanpa menyentuh Stage 0–13, hanya atas persetujuan Doni).

---

## 8. Handoff & Langkah Berikutnya

- **Status Saat Ini:**
  - Stage 13: **`LOCAL ACCEPTED AND ARCHIVED`** ([`014-stage-13-wifi-ntp/final/README.md`](../014-stage-13-wifi-ntp/final/README.md)).
  - Stage 14: **`READY FOR LOCAL REVIEW`** (arsip `artifact/015-stage-14-blynk/final/` **sengaja belum dibuat** menunggu acceptance eksplisit Doni).
- **Usulan Tepat Satu Langkah Berikutnya:**
  - Menunggu review & keputusan eksplisit Doni atas Stage 14 (`ACCEPT STAGE 14 LOCAL IMPLEMENTATION AND VERIFICATION`), dilanjutkan pengarsipan `artifact/015-stage-14-blynk/final/` sesuai `STD-ARTIFACT-01`, lalu **Stage 15 — Offline Operation & Local Queue Buffering** (ring buffer RAM statis kapasitas 64 record per `SystemConfig::kOfflineLogBufferCapacity` yang me-replay FIFO ke `CloudClient::submitHandoverReplayEvent()`).
- **File Wajib Dibaca Agent Penerus:**
  - [`artifact/README.md`](../README.md)
  - [`artifact/015-stage-14-blynk/000-checkpoint.md`](000-checkpoint.md)
  - [`artifact/015-stage-14-blynk/001-plan.md`](001-plan.md)
  - [`artifact/015-stage-14-blynk/002-dashboard-configuration-guide.md`](002-dashboard-configuration-guide.md)
  - [`artifact/015-stage-14-blynk/003-empirical-protocol.md`](003-empirical-protocol.md)
  - [`artifact/015-stage-14-blynk/004-local-implementation-and-review.md`](004-local-implementation-and-review.md)
  - [`code_hardware/include/cloud/CloudClient.hpp`](../../code_hardware/include/cloud/CloudClient.hpp)
  - [`code_hardware/src/cloud/CloudClient.cpp`](../../code_hardware/src/cloud/CloudClient.cpp)
