# Stage 12 — Category Counter Management & Local OLED Synchronization: Local Implementation, Verification & Independent Review

**Waktu:** `2026-12-13T17:21:00+07:00` (WIB)  
**Agent / Runtime:** Antigravity CLI (`agy`) · Native inline execution + native AGY read-only subagent `research` (`0efa787a-889e-4027-844b-8d24c88002d7`)  
**Stage & Jenis Pekerjaan:** Stage 12 — Category Counter Management & Local OLED Synchronization (Local Implementation, TDD, Mutation Testing, Build & Independent Review)  
**Status:** **`READY FOR LOCAL REVIEW`** *(belum diarsipkan ke `final/` sebelum penerimaan lokal Doni; Wokwi runtime & physical OLED/hardware bench `NOT RUN`; Stage 13–16 `NOT STARTED`)*

---

## 1. Baseline & Batas Scope

- **Repository:** `Doni-15/orange-sorter`
- **Branch / HEAD:** `master` @ `89e05c1a25a2f7be879b9d2321c39224c37d5be2`
- **Checkpoint sebelum Stage 12:** Stage 0–9, 10A–10B, dan **Stage 11 `LOCAL ACCEPTED AND ARCHIVED`** ([`012-stage-11-event-logging/final/README.md`](../012-stage-11-event-logging/final/README.md)). Baseline manifest pre-Stage 12: [`evidence/12-source-before.sha256`](evidence/12-source-before.sha256) (111 file, identik byte-per-byte dengan `11/final/evidence/11-source.sha256`).
- **Otorisasi:** Doni memberikan `APPROVE STAGE 12 LOCAL IMPLEMENTATION` berdasarkan `STD-DEV-01`.
- **Production Timing Gate:** `OPEN` · **Production Firmware:** `DISARMED` (`main.cpp == HEAD`, 0 simbol `orange_sorter::` app/hw/classification/calibration/cloud pada `firmware.elf`).
- **Skills yang Digunakan:**
  - `using-superpowers` (`.agents/skills/using-superpowers/SKILL.md` + `antigravity-tools.md`, native)
  - `writing-plans` (`.agents/skills/writing-plans/SKILL.md`, native — [`001-plan.md`](001-plan.md))
  - `test-driven-development` (`.agents/skills/test-driven-development/SKILL.md`, native — RED → GREEN → REFACTOR + Review-Fix RED → GREEN)
  - `systematic-debugging` (`.agents/skills/systematic-debugging/SKILL.md`, native — analisis surviving mutant #16 & defect review C-01/C-02/I-01..I-03)
  - `requesting-code-review` & `receiving-code-review` (`.agents/skills/requesting-code-review/SKILL.md`, `.agents/skills/receiving-code-review/SKILL.md`, native — review & re-verifikasi independen via subagent `research`)
  - `verification-before-completion` (`.agents/skills/verification-before-completion/SKILL.md`, native)
- **Non-Goals (Sengaja Tidak Diubah):**
  - `OrangeSorter.{hpp,cpp}`, `SortingEventLogger.{hpp,cpp}`, `Display.{hpp,cpp}`, `SortingRecord.hpp`, `Logger.hpp`, `main.cpp`, `Pins.hpp`, `HardwareConfig.hpp`, `SystemConfig.hpp`, `BlynkConfig.hpp`, section ESP32 `platformio.ini`, `simulasi_opengl/`, `skills-main/`, `superpowers-main/`, soal resmi, dan seluruh arsip `final/` sebelumnya tetap 100% utuh byte-per-byte.
  - Tidak membuat generic event bus, observer framework, persistent NVS/EEPROM storage, WiFi/NTP (Stage 13), Blynk telemetry (Stage 14), offline queue (Stage 15), atau arming/flashing.

---

## 2. File Terdampak & Rekonsiliasi Kontrak terhadap [`001-plan.md`](001-plan.md)

### File Baru / Diubah
| File | Perubahan | Alasan |
|---|---|---|
| `code_hardware/include/application/SortingCounters.hpp` | Baru | Pemilik state counter kategori tunggal (zero-heap, RAM-only) dengan kontrak bersama `hardware::SortingCountersSnapshot`, `CounterError`, `CounterBucket`, `CounterUpdate`, dan `CounterDiagnostics` (64-bit exact conservation invariants). |
| `code_hardware/src/application/SortingCounters.cpp` | Baru | Validasi fail-closed (`Rejected` dengan flag gate/exit ditolak), increment kategori khusus confirmed chamber exit dengan rute & sudut S2 cocok Stage 9, penanganan khusus `Fault` setelah confirmed exit (tanpa kehilangan/ganda), anti-duplicate/stale/out-of-order + rollover `UINT32_MAX -> 1`, dan saturasi overflow `UINT32_MAX`. |
| `code_hardware/include/application/SortingOutcomePipeline.hpp` | Baru | Single-consumer coordinator menyatukan `SortingCounters` dan `SortingEventLogger` di belakang satu pemanggilan `OrangeSorter::takeOutcome()`, `DisplaySyncView`, `PipelineStepResult` (`logAccepted` eksplisit), dan Option A `canFlushFullDisplay(state, sensorBusIdle)` + `syncDisplayIfAllowed()`. |
| `code_hardware/src/application/SortingOutcomePipeline.cpp` | Baru | Implementasi zero-heap single-consumer backpressure, atomic overflow/duplicate handling, `isOnline` change tracking (`lastSyncedOnline_`), dan phase-isolated OLED sync. |
| `code_hardware/test/native/test_counters/` | Baru | `Oracle.hpp` (independent `ReferenceCounterOracle` tanpa berbagi logika produksi), `Behavior.hpp` (exhaustive 9×5, boundary, overflow, 2,500-step randomized seed `0xEC010012`, OLED Option A), `Integration.hpp` (integrasi `OrangeSorter` + `SortingEventLogger` + `Display` aktual termasuk 18 siklus campuran, 92 ms flush guard, active Fault-drain, 1-byte partial write, `EventLine`, overflow & duplicate via `poll()`), `test_main.cpp` (14 test cases). |
| `code_hardware/platformio.ini` | +2 token di `[env:native]` | Menambahkan `+<application/SortingCounters.cpp> +<application/SortingOutcomePipeline.cpp>` pada `[env:native]` saja; section ESP32 identik byte-per-byte dengan `11/final/source/platformio.ini`. |

### Klarifikasi & Rekonsiliasi terhadap Rencana Historis [`001-plan.md`](001-plan.md)
Sesuai `AGENTS.md §8A`, `001-plan.md` dipertahankan immutable; tiga penyempurnaan hasil independent review dicatat secara eksplisit di sini:
1. **Option A Full-Frame OLED Guard (`C-01`, `001-plan.md §2C`):** Full blocking SSD1306 I²C flush (`~92 ms @ 100 kHz`) **dilarang pada `SystemState::Idle`** (karena `OrangeSorter` tetap `running_ == true` dengan batas gap `≤5 ms` pada Option A `006-10a-timing-decision.md:19, 28`) maupun saat `Fault` masih menjalankan bounded Wire cleanup (`sensorBusIdle == false`). `canFlushFullDisplay(state, sensorBusIdle)` mengizinkan full flush **HANYA** ketika `sensorBusIdle && (state == SystemState::Hold || state == SystemState::Fault)`. Pembaruan OLED live saat armed (`Idle`) akan membaca `displayView()` yang sama melalui transaksi I²C bertahap di bawah gate T03/T07 (Stage 10C / fisik).
2. **Kontrak Atomik `CounterOverflow` (`I-02`, `001-plan.md:35, 47, 65`):** Pada `CounterOverflow`, counter tersaturasi pada `UINT32_MAX` (nol wrap-around), `diagnostics_.overflowDetected` di-latch `true`, `lastSeenCycleId_` tidak maju, dan `SortingOutcomePipeline` menerapkan **fail-closed atomik** (`consumedOutcome = true`, `logAccepted = false`, `counterError = CounterOverflow`, `logError = EventLogError::Ok`): `logger_.accept()` sengaja tidak dipanggil agar `counters_.lastSeenCycleId() == logger_.lastAcceptedCycleId()` dan invariant 1-to-1 `totalAccountedCycles == emittedCount + hasPendingRecord` tidak pernah split-brain; caller menangani error overflow secara eksplisit.
3. **Pelacakan Perubahan `[ONLINE]`/`[OFFLINE]` (`I-01`) & Konservasi 64-bit (`M-03`):** `SortingOutcomePipeline` melacak `lastSyncedOnline_` agar perubahan status konektivitas saat `!displayDirty_` tetap menyegarkan indikator OLED, dan seluruh counter pada `CounterDiagnostics` menggunakan `uint64_t` agar `totalAccountedCycles == confirmedExitCycles + rejectedOrFaultBeforeExitCycles` serta `confirmedExitCycles == completedSuccessCycles + faultAfterExitCycles` berlaku eksak tanpa saturasi.
4. **Catatan Stub Phase 0:** `OrangeSorter::counters()` (`OrangeSorter.hpp:114`) tetap inert all-zero stub; seluruh konsumen lokal (OLED) maupun cloud (Blynk Stage 14) wajib membaca eksklusif dari `SortingOutcomePipeline::countersSnapshot()` / `displayView()`.

---

## 3. Matriks Pengujian Aktual & Evidence (`STD-TEST-01`–`08`)

### A. Ringkasan Gate Verifikasi (Seluruhnya Fresh pada Revisi Final)

| Gate | Command Aktual | Exit | Hasil | Bukti |
|---|---|---|---|---|
| Initial TDD RED (stub) | `pio test -d code_hardware -e native -f native/test_counters -v` | `1` | **11/11 behavioral FAIL** *(catatan transparan: runner historis pada stub berakhir dengan `SIGSEGV` setelah 11/11 FAIL; tidak terjadi pada GREEN/native/ASan)* | [`evidence/12-tdd-red.txt`](evidence/12-tdd-red.txt) |
| Review-Fix TDD RED (pre-fix) | `pio test -d code_hardware -e native -f native/test_counters -v` | `1` | **3/3 targeted defect FAIL** (`I-01` `isOnline` flip, `C-02` `Rejected`+exit, `C-01` `Idle` flush), 0 warnings | [`evidence/12-review-red.txt`](evidence/12-review-red.txt) |
| Stage 12 TDD GREEN | `pio test -d code_hardware -e native -f native/test_counters -v` | `0` | **14/14 PASS** | [`evidence/12-tdd-green.txt`](evidence/12-tdd-green.txt) |
| Full Native Regression | `pio test -d code_hardware -e native -v` | `0` | **232/232 PASS** (14 suites: 218 baseline + 14 Stage 12) | [`evidence/12-native.txt`](evidence/12-native.txt) |
| Full ASan + UBSan | `bash code_hardware/scripts/verify_native_sanitizers.sh -v` | `0` | **232/232 PASS** (`-fsanitize=address,undefined -Werror -Wshadow`), 0 leaks/UB | [`evidence/12-sanitizer.txt`](evidence/12-sanitizer.txt) |
| Targeted Mutation Suite | `python3 artifact/013-stage-12-counters/evidence/check-12-mutations.py` | `0` | **26/26 non-equivalent mutations detected** (0 survivors) | [`evidence/12-mutations.txt`](evidence/12-mutations.txt) |
| 10 ESP32 Target Builds | `pio run -d code_hardware -e <env>` (`esp32doit-devkit-v1`, `smoke_01..08`, `timing_10a`) | `0` | **10/10 SUCCESS**, **0 project warnings** | [`evidence/12-build.txt`](evidence/12-build.txt) |
| Integrity, Zero-Heap & Disarmed ELF | `xtensa-esp32-elf-nm -u -C`, `diff`, `sha256sum -c` (semua 11 arsip historis) | `0` | `ZERO_HEAP_AND_ZERO_EXCEPTIONS_OBJ_OK`, `DISARMED_ELF_ISOLATION_OK`, `11/11` arsip OK, `119/119` source & `11/11` evidence SHA-256 OK | [`evidence/12-integrity.txt`](evidence/12-integrity.txt) · [`evidence/12-source.sha256`](evidence/12-source.sha256) · [`evidence/12-evidence.sha256`](evidence/12-evidence.sha256) |
| Wokwi Runtime / Physical OLED & Bench / Hosted Blynk | — | — | **`NOT RUN`** (per `STD-DEV-01` & pembatasan sesi; production timing gate `OPEN`, firmware `DISARMED`) | N/A |

### B. Matriks 14 Test Cases Stage 12 (`test_counters`)

| # | Test Case | Cakupan Kontrak & Independent Oracle | Status (Native & ASan/UBSan) |
|---|---|---|---|
| 1 | `test_exhaustive_nine_combinations_across_all_dispositions_against_oracle` | 45 kasus eksaustif (9 kombinasi `Maturity × Size` × 5 varian: `Success`, `Fault` after exit `commandedOpen=true/false`, `Fault` before exit, `Rejected`) vs `ReferenceCounterOracle` + conservation invariants + `physicalArrivalConfirmed==false` | PASS |
| 2 | `test_fault_before_exit_timeout_invalid_echo_and_mismatched_angle_never_count_category` | Classification success tanpa exit, `Timeout`, invalid echo (`Sensor`), `Fault` setelah exit dengan sudut menyimpang (`+10°`), dan batas toleransi sudut `±0.05°` (`35.06°` Invalid vs `35.04°` Matang) | PASS |
| 3 | `test_duplicate_stale_out_of_order_invalid_and_sequence_rollover` | Reused `CounterBucket`/`CounterUpdate` clearing, invalid event, duplicate, stale/out-of-order, rollover `UINT32_MAX-1 -> UINT32_MAX -> 1 -> 2`, replay lintas rollover, dan exact `delta == INT32_MAX` vs `INT32_MAX+1` | PASS |
| 4 | `test_counter_overflow_saturates_without_wraparound_for_all_four_buckets` | `UINT32_MAX-1 -> UINT32_MAX` PASS & `UINT32_MAX -> CounterOverflow` saturated tanpa wrap di keempat bucket, `SortingCounters::reset()` membersihkan `overflowDetected`, serta atomic overflow di `SortingOutcomePipeline::ingest()` (`logAccepted=false`) + bucket lain tetap bekerja | PASS |
| 5 | `test_snapshot_immutability_repeated_reads_and_reset_restart_semantics` | Repeated snapshot reads, mutasi salinan `snapshot()` & `displayView()` tidak memengaruhi state internal, dan `resetSession()` atomik mengizinkan restart dari `cycleId=1` | PASS |
| 6 | `test_pipeline_backpressure_partial_writes_retries_and_no_double_counting` | `InvalidConfig`, `Busy` (`consumedOutcome=false`), `SinkUnavailable`, TX full, `SinkError` (`0`/oversize), chunked retry berulang tanpa double-count, exact golden CSV match, duplicate ingest, dan `discardPendingLog()` | PASS |
| 7 | `test_fixed_seed_randomized_2500_step_sequence_against_reference_oracle` | 2,500 langkah acak seed `0xEC010012` (rollover awal `UINT32_MAX-25`, mix Success/Fault-after-exit/Fault-before-exit/Rejected/Duplicate/Stale/Invalid/Reset/Backpressure/SinkError) diverifikasi step-by-step terhadap `ReferenceCounterOracle` + 1-to-1 CSV round-trip | PASS |
| 8 | `test_oled_sync_option_a_phase_guard_snapshot_consistency_and_display_failures` | 15×2 Option A matrix `canFlushFullDisplay(state, sensorBusIdle)`, pre-event sync, `NotInitialized`, `RenderFailed` retry, exact 8-row OLED match vs `displayView()`, dan `isOnline` flip (`false -> true` & retry `true -> false`) saat `!displayDirty_` | PASS |
| 9 | `test_rejects_impossible_rejected_with_gate_or_exit_flags` | 3 varian `Rejected` dengan `openAccepted`/`commandedOpen`/`chamberExit` ditolak fail-closed sebagai `InvalidEvent` baik di `SortingCounters` maupun `SortingOutcomePipeline` | PASS |
| 10 | `test_integration_single_consumer_backpressure_and_oled_sync_with_real_sorter` | Integrasi `OrangeSorter` + `SortingOutcomePipeline` + `Display`: unavailable/TX full sebelum & sesudah header, partial write + `SinkError` + two-cycle pending backpressure, simulasi 92 ms Option A deferral di `Idle` (`f.step()` tetap `Idle`), dan exact OLED sync di `Hold` | PASS |
| 11 | `test_integration_18_mixed_consecutive_fruits_including_fault_after_exit_and_rejected` | 18 siklus nyata beruntun (15 sukses lintas 3 kelas/3 ukuran + 1 `Rejected` + 1 `Fault` sebelum exit + 1 `Fault` setelah confirmed exit di `WaitingClearance`) memverifikasi paritas 1-to-1 antara counter (`5,5,6,2`), diagnostik (`18=15+1+2`), 18 baris CSV, dan 8 baris OLED | PASS |
| 12 | `test_integration_sequence_rollover_and_session_restart_with_real_sorter` | `OrangeSorter` rollover `UINT32_MAX -> 1 -> 2` lalu `resetSession()` + rekonstruksi `OrangeSorter` baru di `cycleId=1` | PASS |
| 13 | `test_integration_option_a_fault_drain_defers_oled_until_sensor_bus_idle` | `Measuring -> Fault` dengan `f.active==true` menahan full 92 ms OLED flush hingga bounded Wire drain tuntas (`f.abandons==0`), lalu flush OLED berhasil saat `sensorBusIdle==true` | PASS |
| 14 | `test_integration_poll_edge_cases_1byte_eventline_overflow_duplicate_and_guards` | `poll()` pada `Idle`, `InvalidConfig`, unbound sink, 1-byte-at-a-time partial write (>100 step, 0 double-count), `EventLine` dengan `emitCsvHeaderFirst=true` vs golden `EventLine`, `CounterOverflow` via `poll()` + recovery bucket lain, dan `DuplicateCycle` via reconstructed `OrangeSorter` | PASS |

---

## 4. Mutation Testing & Analisis Surviving Mutants (`26/26` Detected)

- Pada run pertama (`20` mutasi), **19/20** terdeteksi dan **1** mutant bertahan (#16: `allow ingest while logger pending`), karena test `Busy` sebelumnya belum mengecek `consumedOutcome == false` & `counterError == Ok`. Penambahan assertion eksplisit dan pembersihan duplikasi guard overflow di `SortingCounters::apply()` menutup celah tersebut.
- Pada Pass-2 pasca-review, Mutasi #19 (sebelumnya #21) diperbaiki agar benar-benar melewati `CounterOverflow` masuk ke `logger_.accept()` (split-brain nyata), dan 6 mutasi baru ditambahkan untuk `C-01a`, `C-01b`, `C-02`, `I-01`, `InvalidConfig` di `poll()`, dan `logger_.resetSession()`.
- Hasil akhir pada [`evidence/12-mutations.txt`](evidence/12-mutations.txt): **26/26 non-equivalent mutations detected (0 survivors)**.

---

## 5. Independent Code Review & Re-Verification

Independent adversarial review oleh native AGY read-only subagent `research` (`0efa787a-889e-4027-844b-8d24c88002d7`):
- **Pass 1 Verdict:** `NEEDS REMEDIATION` (**2 Critical**: `C-01` Option A OLED flush di `Idle` & active Fault-drain, `C-02` `Rejected` dengan flag exit diterima; **3 Important**: `I-01` flip `isOnline` diabaikan, `I-02` kejelasan kontrak `CounterOverflow`, `I-03` perbaikan mutasi split-brain & 8 branch belum teruji; **3 Minor**: `M-01..M-03`).
- **Remediasi:** Seluruh defect direproduksi via TDD RED ([`12-review-red.txt`](evidence/12-review-red.txt)), diperbaiki minimal & bersih, dan seluruh verification gate + manifest diulang segar.
- **Pass 2 Independent Re-Verification Verdict:** **`READY FOR LOCAL REVIEW`** (**0 Critical, 0 Important, 0 Minor remaining**; 119/119 source SHA-256, 11/11 evidence SHA-256, 10/10 arsip historis, zero-heap/zero-exception `.o`, dan disarmed `firmware.elf` terverifikasi langsung pada disk).

---

## 6. Residual Risks, Keterbatasan & Blockers

1. **Tidak ada persistensi lintas reboot/power loss:** counter dan status display disimpan di RAM sesi berjalan; persistensi / offline cloud queue adalah scope Stage 15.
2. **Live OLED update saat armed (`SystemState::Idle`) menunggu transaksi bertahap:** sesuai Option A (`006-10a-timing-decision.md:28`), full blocking SSD1306 flush (~92 ms @ 100 kHz) diblokir di `Idle` agar tidak memicu `CycleReason::Timing`; pembaruan live saat armed memerlukan sliced I²C transaction & gate T03/T07 baru (atau saat masuk `Hold`/`Fault` quiescent).
3. **Klaim fisik dibatasi jujur:** counter kategori menghitung **confirmed chamber exit** pada rute `targetBin` yang sah, **bukan** bukti fisik buah sampai ke dasar wadah (`physicalArrivalConfirmed == false`).
4. **Wokwi runtime & physical OLED/hardware bench `NOT RUN`:** OLED fisik tetap ditunda dari MVP v1 (tetapi tetap syarat PAS); production timing gate tetap `OPEN` dan firmware produksi tetap `DISARMED`.

---

## 7. Handoff

- **Status saat ini:** Stage 11 **`LOCAL ACCEPTED AND ARCHIVED`**; **Stage 12 `READY FOR LOCAL REVIEW`** (menunggu peninjauan & penerimaan lokal Doni sebelum pengarsipan ke `artifact/013-stage-12-counters/final/`).
- **Satu usulan pekerjaan berikutnya:** Setelah Doni memberikan penerimaan lokal Stage 12 (`ACCEPT STAGE 12`) dan mengarsipkan `artifact/013-stage-12-counters/final/`, lanjutkan ke **Stage 13 — Non-Blocking WiFi & NTP Time Synchronization** (tetap menjaga offline-first non-blocking dan production firmware `DISARMED`).
- **Precondition untuk agent penerus:** Baca `artifact/README.md`, laporan ini, [`001-plan.md`](001-plan.md), [`code_hardware/include/application/SortingCounters.hpp`](../../code_hardware/include/application/SortingCounters.hpp), [`code_hardware/include/application/SortingOutcomePipeline.hpp`](../../code_hardware/include/application/SortingOutcomePipeline.hpp), dan verifikasi [`evidence/12-source.sha256`](evidence/12-source.sha256). Jangan membuat `final/` atau auto-start Stage 13 sebelum persetujuan Doni.
