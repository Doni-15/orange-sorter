# Stage 11 — Per-Fruit Event Logging: Local Implementation, Verification & Independent Review

**Waktu:** `2026-12-13T16:45:00+07:00` (WIB)  
**Agent / Runtime:** Antigravity CLI (`agy`) · Native inline execution + native AGY read-only subagent `research` (`78fef954-6124-4e77-8fa4-92962349395e`)  
**Stage & Jenis Pekerjaan:** Stage 11 — Per-Fruit Event Logging (Local Implementation, TDD, Mutation Testing, Build & Independent Review)  
**Status:** **`READY FOR LOCAL REVIEW`** *(belum diarsipkan ke `final/` sebelum penerimaan lokal Doni; Wokwi runtime & hardware serial bench `NOT RUN`; Stage 12–16 `NOT STARTED`)*

---

## 1. Baseline & Batas Scope

- **Repository:** `Doni-15/orange-sorter`
- **Branch / HEAD:** `master` @ `89e05c1a25a2f7be879b9d2321c39224c37d5be2`
- **Checkpoint sebelum Stage 11:** Stage 0–9 & 10A–10B `LOCAL ACCEPTED AND ARCHIVED`. Baseline manifest pre-Stage 11 tercatat di [`evidence/11-source-before.sha256`](evidence/11-source-before.sha256) (101 file).
- **Otorisasi:** Izin implementasi lokal Stage 11 diberikan Doni berdasarkan `STD-DEV-01` tanpa perubahan arsitektur material pada FSM `OrangeSorter`.
- **Production Timing Gate:** `OPEN` · **Production Firmware:** `DISARMED` (`main.cpp == HEAD`, 0 simbol `SortingEventLogger`/`OrangeSorter`/actuator di `firmware.elf`).
- **Skills yang Digunakan:**
  - `using-superpowers` (`.agents/skills/using-superpowers/SKILL.md` + `antigravity-tools.md`, native)
  - `writing-plans` (`.agents/skills/writing-plans/SKILL.md`, native — [`001-plan.md`](001-plan.md))
  - `test-driven-development` (`.agents/skills/test-driven-development/SKILL.md`, native — RED → GREEN → REFACTOR + Review-RED → GREEN)
  - `systematic-debugging` (`.agents/skills/systematic-debugging/SKILL.md`, native — analisis `ClassificationAdmission::labelsOnly()` dan analisis 5 surviving mutant awal)
  - `requesting-code-review` & `receiving-code-review` (`.agents/skills/requesting-code-review/SKILL.md`, `.agents/skills/receiving-code-review/SKILL.md`, native — review & re-verifikasi via subagent `research`)
  - `verification-before-completion` (`.agents/skills/verification-before-completion/SKILL.md`, native)
- **Non-Goals (Sengaja Tidak Diubah):**
  - `OrangeSorter.{hpp,cpp}`, `SortingRecord.hpp`, `Logger.hpp`, `main.cpp`, `Pins.hpp`, `HardwareConfig.hpp`, `SystemConfig.hpp`, `BlynkConfig.hpp`, `Display.{hpp,cpp}`, seluruh driver Stage 1–9 & 10A, section ESP32 `platformio.ini`, `simulasi_opengl/`, `skills-main/`, `superpowers-main/`, soal resmi, dan seluruh arsip `final/` sebelumnya tetap 100% tidak disentuh.
  - Tidak mengimplementasikan counter (Stage 12), WiFi/NTP (Stage 13), Blynk telemetry (Stage 14), offline persistent ring buffer (Stage 15), atau arming/flashing.

---

## 2. File Terdampak & Klarifikasi Desain terhadap `001-plan.md`

### File Baru / Diubah
| File | Perubahan | Alasan |
|---|---|---|
| `code_hardware/include/application/SortingEventLogger.hpp` | Baru | Kontrak publik Stage 11: `EventLogError`, `EventLogFormat`, `SortingEventRecord`, `SerialOutputPort`, `EventLoggerConfig`, konstanta skema CSV 24 kolom, fungsi murni mapping/validasi/formatting, dan kelas zero-heap `SortingEventLogger`. |
| `code_hardware/src/application/SortingEventLogger.cpp` | Baru | Implementasi zero-heap, fixed-buffer, fail-closed, deterministic CSV (RFC-4180) & `EventLine`, serta bounded incremental `SerialOutputPort` flush + `pollFrom(OrangeSorter&)`. |
| `code_hardware/test/native/test_event_logging/Oracle.hpp` | Baru | Independent RFC-4180 CSV parser (`parseSingleCsvRow`), independent golden CSV builder (`buildExpectedGoldenCsvRow`), independent golden EventLine builder (`buildExpectedGoldenEventLine`), dan behavioral `FakeSerialSink`. |
| `code_hardware/test/native/test_event_logging/Behavior.hpp` | Baru | 10 unit/contract test suite mencakup seluruh 9 kombinasi valid, Rejected/Fault, invalid/missing/partial/stale/tampered/extreme/NaN/Inf/rollover, exact buffer boundaries, RFC-4180 escaping, worst-case 64-quote payload, dan sink partial-write/error/backpressure/duplicate/reset. |
| `code_hardware/test/native/test_event_logging/Integration.hpp` | Baru | 5 integration test suite langsung terhadap `OrangeSorter` aktual (backpressure unavailable/full/header-first/two-cycle pending, partial writes, `SinkError` recovery, multi-bin/Rejected/Fault, non-interference invariant, `UINT32_MAX -> 1` rollover, `EventLine` header suppression). |
| `code_hardware/test/native/test_event_logging/test_main.cpp` | Baru | Runner Unity untuk 15 test cases Stage 11. |
| `code_hardware/platformio.ini` | +1 token di `[env:native]` | Menambahkan `+<application/SortingEventLogger.cpp>` ke `build_src_filter` `[env:native]` saja; seluruh section ESP32 (`common_esp32`, `esp32doit-devkit-v1`, `smoke_01..08`, `timing_10a`) identik byte-per-byte dengan `10b/final/source/platformio.ini`. |

### Klarifikasi atas Rencana Historis [`001-plan.md`](001-plan.md)
Sesuai `AGENTS.md §8A`, `001-plan.md` dipertahankan apa adanya dan dua penyempurnaan implementasi dicatat di sini:
1. **Ukuran buffer internal `kEventMaxPayloadBytes = 448u`** (naik dari estimasi awal `384u` di `001-plan.md:48`): perhitungan matematis worst-case (`UINT32_MAX` ×4, `REJECTED`, `STARTUP_OCCUPIED`, `65535` ×4, `4000.00`/`400.00`, `W2_SETENGAH_MATANG`, `PROVISIONAL`, `-38.0`, dan `model_version` 64 tanda kutip ganda = 130 byte escaped CSV) membutuhkan maksimal **341 B** (CSV) dan **357 B** (EventLine). Kapasitas `448 B` memberi headroom ≥91 B sehingga record valid tidak pernah mengalami `BufferTooSmall` internal.
2. **Penolakan karakter kontrol (`< 0x20` atau `> 0x7E`, termasuk `\r`, `\n`) pada `modelVersion`** (memperketat `001-plan.md:66`): mencegah injeksi baris pada output Serial single-line (`CsvRow` maupun `EventLine`), sementara RFC-4180 quoting/escaping penuh tetap diterapkan untuk `,` dan `"`.
3. **Precondition session coupling pada `pollFrom(OrangeSorter&)`:** karena `OrangeSorter::takeOutcome()` bersifat consuming (kontrak Stage 10B dikunci), apabila caller merekonstruksi `FruitPresenceTracker`/`OrangeSorter` (mulai ulang `cycleId = 1`), caller wajib memanggil `logger.resetSession()` terlebih dahulu — didokumentasikan eksplisit di `SortingEventLogger.hpp:107-109`.

---

## 3. Semantik Kejujuran Data & Batas Timing/Ownership

- **Pemisahan Mandatory PAS Fields vs Diagnostic Metadata:** `SortingEventRecord` membungkus `models::SortingRecord record` (field wajib Soal Bagian A: `sequenceId`, `uptimeMs`, `timestampIso`, `measurement`, `classification`, `servoS2AngleDeg`, `gateReleased`, `syncedToCloud`) secara terpisah dari metadata diagnostik (`disposition`, `reason`, `attemptId`, `hasMeasurement/hasColor/hasSize/hasClassification/hasRoute/hasGuideCommandDeg`, `openAccepted`, `commandedOpen`, `chamberExit`).
- **Kejujuran Kontrak:**
  - `record.timestampIso` selalu `""` dan kolom CSV `time_mode` selalu `UPTIME_MS` (tidak mengarang waktu NTP sebelum Stage 13).
  - `record.syncedToCloud` selalu `false` (tidak mengklaim sinkronisasi cloud sebelum Stage 14/15).
  - Field opsional absen tidak pernah diisi `0` / `0.0`: `record.servoS2AngleDeg = quiet_NaN()` (kompatibel dengan `Display::showSortingSummary()` yang menampilkan `"--"` saat non-finite), kolom CSV kosong `""`, dan `EventLine` menampilkan `"--"`.
  - Sudut negatif sub-persepuluh `(-0.05f, 0.0f)` dinormalisasi lewat `normalizeTenthsZero` agar `%.1f` tidak pernah mengeluarkan `"-0.0"`.
  - `servo_s2_cmd_deg` adalah sudut perintah mekanis (bukan measured physical angle); `target_bin` adalah target logis (bukan bukti landing fisik); `chamber_exit` adalah konfirmasi keluar ruang ukur (bukan konfirmasi masuk wadah); `gateReleased == (commandedOpen && chamberExit)`.
  - `Fault` dan `Rejected` tidak pernah disamakan dengan `Success` (`Success` wajib `reason == None`, seluruh pengukuran/label/route/guide cocok aturan Stage 9 & `angleForBin`, dan `openAccepted && commandedOpen && chamberExit`).
- **Timing, Zero-Heap & Backpressure:**
  - **Zero heap allocation** terverifikasi pada source (`ZERO_HEAP_OK`) maupun tabel simbol objek Xtensa ESP32 `SortingEventLogger.cpp.o` (`ZERO_HEAP_OBJ_OK`: 0 simbol `operator new`/`malloc`/`calloc`/`realloc`/`free`).
  - Setiap pemanggilan `pump()` atau `pollFrom()` menulis maksimal `min(remaining, availableForWrite(), maxBytesPerPump)` byte tanpa loop blocking.
  - `pollFrom(OrangeSorter&)` memeriksa validitas config, `hasPending()`, `sink.ready()`, `sink.availableForWrite() > 0`, dan antrean header **sebelum** pernah memanggil `sorter.takeOutcome()`, sehingga pending-outcome backpressure `OrangeSorter` terjaga utuh tanpa kehilangan atau duplikasi event.

---

## 4. Matriks Pengujian Aktual & Evidence (`STD-TEST-01`–`08`)

### A. Ringkasan Gate Verifikasi (Seluruhnya Fresh pada Revisi Final)

| Gate | Command Aktual | Exit | Hasil | Bukti |
|---|---|---|---|---|
| Initial TDD RED (stub) | `pio test -d code_hardware -e native -f native/test_event_logging -v` | `1` | **14/14 behavioral FAIL**, 0 compile warning | [`evidence/11-tdd-red.txt`](evidence/11-tdd-red.txt) |
| Review-Fix TDD RED (pre-fix) | `pio test -d code_hardware -e native -f native/test_event_logging -v` | `1` | **3/3 targeted bug FAIL** (`!hasClassification` stale fields, `-0.04f -> -0.0`, `queueCsvHeader` on `EventLine`) | [`evidence/11-review-red.txt`](evidence/11-review-red.txt) |
| Stage 11 TDD GREEN | `pio test -d code_hardware -e native -f native/test_event_logging -v` | `0` | **15/15 PASS** | [`evidence/11-tdd-green.txt`](evidence/11-tdd-green.txt) |
| Full Native Regression | `pio test -d code_hardware -e native -v` | `0` | **218/218 PASS** (13 suite: 203 baseline + 15 Stage 11) | [`evidence/11-native.txt`](evidence/11-native.txt) |
| Full ASan + UBSan | `bash code_hardware/scripts/verify_native_sanitizers.sh -v` | `0` | **218/218 PASS** (`-fsanitize=address,undefined -Werror -Wshadow`), 0 leak/UB | [`evidence/11-sanitizer.txt`](evidence/11-sanitizer.txt) |
| Targeted Mutation Suite | `python3 artifact/012-stage-11-event-logging/evidence/check-11-mutations.py` | `0` | **23/23 non-equivalent mutations detected** (0 survivors) | [`evidence/11-mutations.txt`](evidence/11-mutations.txt) |
| 10 ESP32 Target Builds | `pio run -d code_hardware -e <env>` (`esp32doit-devkit-v1`, `smoke_01..08`, `timing_10a`) | `0` | **10/10 SUCCESS**, **0 project warnings** | [`evidence/11-build.txt`](evidence/11-build.txt) |
| Integrity, Zero-Heap & Disarmed ELF | `xtensa-esp32-elf-nm`, `diff`, `sha256sum -c` (semua 10 arsip historis) | `0` | `ZERO_HEAP_OBJ_OK`, `DISARMED_ELF_ISOLATION_OK`, `10/10` arsip PASS, `111/111` source & `11/11` evidence SHA-256 OK | [`evidence/11-integrity.txt`](evidence/11-integrity.txt) · [`evidence/11-source.sha256`](evidence/11-source.sha256) · [`evidence/11-evidence.sha256`](evidence/11-evidence.sha256) |
| Wokwi Runtime / Physical Bench / Hosted Blynk | — | — | **`NOT RUN`** (per `STD-DEV-01` & pembatasan sesi; production timing gate `OPEN`, firmware `DISARMED`) | N/A |

### B. Matriks 15 Test Cases Stage 11 (`test_event_logging`)

| # | Test Case | Cakupan Kontrak & Oracle | Status (Native & ASan/UBSan) |
|---|---|---|---|
| 1 | `test_csv_header_exact_and_boundaries` | 24-kolom CSV header round-trip parser, exact `len+1` PASS, `len`/`0`/`nullptr` -> `BufferTooSmall` + buffer cleared | PASS |
| 2 | `test_all_nine_valid_combinations_against_golden_oracle_and_csv_roundtrip` | Seluruh 9 kombinasi `(Maturity × Size)` valid pada `Success`: `SortingRecord` parity, golden CSV exact match, RFC-4180 24-kolom round-trip, dan golden `EventLine` exact match + determinisme | PASS |
| 3 | `test_rejected_and_fault_outcomes_preserve_honest_missing_semantics` | Early `Rejected` (`NaN` angle, empty CSV, `--` EventLine), `Rejected` pada `Unknown` classification, mid-slew `Fault` (`12.5°`), `WaitingSettle` `Fault` (`!chamberExit`), post-exit `Fault` (tetap `FAULT`), `ReleasingFruit` `Fault` (`openAccepted=1, commandedOpen=0, chamberExit=1`), mid-`Measuring` `Fault` (`attemptId` saja tanpa measurement) | PASS |
| 4 | `test_rejects_missing_partial_invalid_enums_and_corrupted_metadata` | Sanity baseline valid + penolakan `cycleId==0`, `Success` dengan reason, `Fault`/`Rejected` tanpa reason, missing/partial measurement, `attemptId` hilang/0/mismatch, provenance invalid/mismatch, invalid enums (semua 7 enum), `modelVersion` null/kosong/`UNINITIALIZED`/control-char/overlong/mismatch, smuggled route di `labels`, route bertentangan Stage 9, orphan fields, sudut luar envelope/mismatch, dan pelanggaran flag gate | PASS |
| 5 | `test_validate_rejects_stale_and_tampered_records_and_clears_reused_buffer` | `validateEventRecord` menolak fabricated `timestampIso`, `syncedToCloud=true`, fabricated `gateReleased`, future/mundur/modular-overflow timestamps (`color=0, size=0x50000000, uptime=0x90000000`), `servoS2AngleDeg=0.0f` saat `!hasGuideCommandDeg`, stale `maturity`/`size` saat `!hasClassification`, flag `has*` tak konsisten; reused buffer kotor dibersihkan pada error; `nullptr`/`capacity=0` guard | PASS |
| 6 | `test_numeric_extremes_nan_infinity_negative_zero_and_rollover` | Penolakan `NaN`, `±Inf`, `<=0`, `<20 mm`, `>4000 mm`; validasi `UINT32_MAX`, `65535`, `4000.00 mm`/`400.00 cm`, rollover `capturedAtMs` melintasi `UINT32_MAX -> 100`, `-0.0f` & `-0.04f` -> `"0.0"`/`"0.0deg"`, dan worst-case 64 tanda kutip ganda (`accept()+pump()`) untuk CSV & EventLine (`<= 448 B`) | PASS |
| 7 | `test_csv_escaping_and_exact_buffer_boundaries` | RFC-4180 escaping `RF,"v1.2",cal` diverifikasi round-trip 24 kolom; exact boundary `exactLen+1` PASS vs `exactLen` FAIL `BufferTooSmall` + zero silent truncation + reused buffer cleared (baik CSV maupun EventLine) | PASS |
| 8 | `test_all_cycle_reasons_and_calibration_origins_format_deterministically` | Pemetaan string seluruh 9 `CycleReason` non-None dan seluruh 3 `CalibrationOrigin` valid via round-trip CSV | PASS |
| 9 | `test_single_byte_partial_write_streams_exact_payload` | Streaming ekstrem 1 byte per `pump()` (`maxBytesPerPump=1, forceWriteCap=1`) menghasilkan exact golden CSV tanpa kehilangan/duplikasi byte | PASS |
| 10 | `test_sink_bounded_partial_writes_errors_backpressure_duplicates_and_reset` | Invalid config (`maxBytesPerPump=0`, invalid format), unbound sink, unavailable (`!ready`), buffer penuh (`txSpace=0`), `SinkError` (`wrote==0`, `wrote>chunk`), bounded chunked retry (`<= maxBytesPerPump`), `Busy`, `DuplicateCycle` & rollover `UINT32_MAX -> 1`, `discardPending()`, `resetSession()`, `queueCsvHeader()` (`Ok`/`Busy`/`InvalidConfig` pada `EventLine`), dan `EventLine` golden match | PASS |
| 11 | `test_integration_backpressure_partial_writes_and_header_first_with_real_sorter` | Integrasi `OrangeSorter` + `SortingEventLogger::pollFrom()`: unavailable, full TX sebelum & sesudah header, partial chunk header-first mempertahankan `LoggingAndReset` backpressure, lalu bounded CSV drain + 24-kolom round-trip | PASS |
| 12 | `test_integration_multi_fruit_bins_rejected_fault_and_non_interference` | 5 siklus nyata (`W1`, `W2`, `W3`, `Rejected/Classification`, `Fault/Stop`) membuktikan non-interference invariant (0 perubahan pada servo PWM, classifier, gate/guide, tracker) dan kejujuran missing fields | PASS |
| 13 | `test_integration_cycle_id_rollover_with_real_sorter` | Integrasi `OrangeSorter` dimulai pada `firstCycleId = UINT32_MAX` → `1` menghasilkan 2 baris CSV valid tanpa kehilangan/duplikasi | PASS |
| 14 | `test_integration_idle_poll_and_invalid_config_preserves_outcome` | `pollFrom()` saat `Idle` return `Ok` dengan 0 write; `pollFrom()` berkonfigurasi invalid (`maxBytesPerPump=0`) return `InvalidConfig` tanpa mengonsumsi `OrangeSorter::outcome_` | PASS |
| 15 | `test_integration_two_cycle_pending_backpressure_sink_error_and_eventline_header_suppression` | Two-cycle pending-record backpressure (Cycle 1 pending menahan Cycle 2 di `LoggingAndReset`), pemulihan `pollFrom()` dari `SinkError`, dan penekanan CSV header pada `EventLine` dengan `emitCsvHeaderFirst=true` | PASS |

---

## 5. Mutation Testing & Analisis Surviving Mutants (`23/23` Detected)

Pada run pertama (`18` mutasi), **13/18** terdeteksi dan **5** mutant bertahan. Analisis akar masalah menghasilkan dua perbaikan substansial:
1. **3 equivalent mutants karena duplikasi validasi (`complete`, `isfinite`, `Success+reason`)** antara `mapOutcomeToEventRecord` dan `validateEventRecord`: direfaktor agar `validateEventRecord` menjadi **Single Source of Truth** untuk semua invariant record sementara `mapOutcomeToEventRecord` hanya memvalidasi kontrak lintas-field `CycleOutcome` yang hilang pasca-proyeksi (anti-smuggled labels & kecocokan metadata `route` vs `labels`/`measurement`).
2. **2 celah uji nyata (real test gaps) yang tertangkap mutation testing:**
   - Guard `elapsedWithinHalfRange(uptimeMs, color.capturedAtMs)` sebelumnya ter-masking oleh cek `size >= color` -> ditutup dengan kasus uji modular span `color=0, size=0x50000000, uptime=0x90000000`.
   - Guard `availableForWrite == 0` di `pollFrom()` sebelumnya ter-masking karena `txSpace == 0` hanya diuji ketika `emitCsvHeaderFirst=true` sebelum header dikirim -> ditutup dengan uji `txSpace == 0` **setelah** header selesai dikirim (memastikan `takeOutcome()` tidak pernah dipanggil saat TX penuh).

Setelah review independen menambahkan 5 mutasi baru (`formatEventLine` ×3, `queueCsvHeader` format guard, dan `-0.04f` sub-tenth zero guard), seluruh **23/23 mutasi non-ekuivalen terdeteksi (0 survivors)** pada [`evidence/11-mutations.txt`](evidence/11-mutations.txt):
- `#1–#3` CSV field ordering (`g`/`b` swap), `mm -> cm` conversion, missing field separator
- `#4–#8` Incomplete measurement, `NaN` diameter, `Fault -> SUCCESS`, `Success` dengan reason, `gateReleased` tanpa `chamberExit`
- `#9–#11` Future/stale modular color timestamp, mismatched `route.provenance`, duplicate `cycleId`
- `#12–#16` CSV truncation dianggap `Ok`, sink write error (`0`/oversize) diabaikan, sink unavailable diabaikan, `pending_` dilepas sebelum selesai, `takeOutcome()` dipanggil saat TX penuh
- `#17–#18` Absent `guideCommandDeg` dicetak `0.0`, RFC-4180 CSV escaping dihilangkan
- `#19–#23` `EventLine` `mm -> cm` conversion, `EventLine` missing RGB difabrikasi `0,0,0,0`, `EventLine` `g`/`b` swap, `queueCsvHeader()` diizinkan pada `EventLine`, dan penghilangan sub-tenth negative zero guard (`-0.04f -> -0.0`)

---

## 6. Independent Code Review & Remediasi

Independent review dilakukan oleh native AGY read-only subagent `research` (`78fef954-6124-4e77-8fa4-92962349395e`):
- **Pass 1 Verdict:** `NEEDS REMEDIATION` (**0 Critical**, **1 Important**, **5 Minor**):
  - **Important #1:** `formatEventLine` belum memiliki independent golden oracle, full-line assertions, dan mutasi terarah. → **FIXED** (`buildExpectedGoldenEventLine` di `Oracle.hpp`, full-line assertions di `Behavior.hpp`, dan mutasi `#19–#21`).
  - **Minor #1:** Sudut negatif `(-0.05f, 0.0f)` seperti `-0.04f` terformat `"-0.0"`. → **FIXED** (TDD RED→GREEN via `normalizeTenthsZero` + mutasi `#23`).
  - **Minor #2:** `queueCsvHeader()` tidak menolak `EventLogFormat::EventLine`. → **FIXED** (TDD RED→GREEN + mutasi `#22`).
  - **Minor #3:** 5 edge case & integration path belum memiliki regression test eksplisit. → **FIXED** (seluruh 5 kasus ditambahkan di `Behavior.hpp` & `Integration.hpp`).
  - **Minor #4:** `!hasClassification` belum menolak stale `maturity`/`size`. → **FIXED** (TDD RED→GREEN di `validateEventRecord`).
  - **Minor #5:** Precondition session-coupling `pollFrom()` & klarifikasi `448 B`/printable ASCII. → **FIXED** (doc comment di `SortingEventLogger.hpp` & bagian §2 laporan ini).
- **Pass 2 Focused Re-Verification Verdict:** **`READY FOR LOCAL REVIEW`** (**0 Critical, 0 Important, 0 Minor remaining**; 111/111 source SHA-256 & 11/11 evidence SHA-256 terverifikasi langsung pada disk).

---

## 7. Residual Risks, Keterbatasan & Blockers

1. **Tidak ada persistensi lintas reboot/power loss:** `SortingEventLogger` adalah single-slot volatile buffer di RAM; persistent/offline cloud queue adalah scope Stage 15.
2. **Tidak ada timestamp dinding NTP:** seluruh timestamp berada dalam mode `UPTIME_MS` hingga Stage 13 (WiFi & NTP sync) terverifikasi.
3. **Arduino `Serial` adapter / bench throughput belum diuji fisik:** `SerialOutputPort` belum dihubungkan ke `main.cpp` (firmware produksi tetap `DISARMED` karena production timing gate Stage 10 masih `OPEN`).
4. **Klaim fisik dibatasi jujur:** `target_bin`, `servo_s2_cmd_deg`, dan `chamber_exit` bukan bukti landing fisik wadah atau sudut mekanis terukur.
5. **Pre-existing non-Stage-11 note:** trailing whitespace lama pada `code_hardware/include/hardware/ColorSensor.hpp:78` sengaja tidak disentuh di luar scope Stage 11.

---

## 8. Handoff

- **Status saat ini:** Stage 10B `LOCAL ACCEPTED AND ARCHIVED`; **Stage 11 `READY FOR LOCAL REVIEW`** (menunggu peninjauan & penerimaan lokal Doni sebelum pengarsipan ke `artifact/012-stage-11-event-logging/final/`).
- **Satu usulan pekerjaan berikutnya:** Setelah Doni memberikan penerimaan lokal Stage 11 dan mengarsipkan `artifact/012-stage-11-event-logging/final/`, lanjutkan ke **Stage 12 — Counters & Local OLED Status Synchronization** (tetap menjaga `OrangeSorter` & single source of truth `SortingEventRecord`/counter, firmware produksi tetap `DISARMED`).
- **Precondition untuk agent penerus:** Baca `artifact/README.md`, laporan ini, [`001-plan.md`](001-plan.md), [`code_hardware/include/application/SortingEventLogger.hpp`](../../code_hardware/include/application/SortingEventLogger.hpp), dan verifikasi [`evidence/11-source.sha256`](evidence/11-source.sha256). Jangan auto-start Stage 12 atau membuat `final/` sebelum persetujuan Doni.
