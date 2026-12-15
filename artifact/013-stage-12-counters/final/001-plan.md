# Stage 12 — Category Counter Management & Local OLED Synchronization Plan

**Waktu:** `2026-12-13T16:56:00+07:00` (WIB)  
**Agent / Runtime:** Antigravity CLI (`agy`) · Native inline execution  
**Status:** `APPROVED FOR LOCAL IMPLEMENTATION` (otorisasi Doni: `APPROVE STAGE 12 LOCAL IMPLEMENTATION`, berdasarkan `STD-DEV-01`, tanpa mengubah kontrak Stage 3, 10B, 11, atau `main.cpp`).  
**Baseline:** `Doni-15/orange-sorter`, branch `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`. Stage 0–9, 10A–10B, & 11 `LOCAL ACCEPTED AND ARCHIVED`. Baseline regresi: **218/218** native & ASan/UBSan PASS, **10/10** ESP32 builds PASS. Production timing gate `OPEN`, firmware produksi `DISARMED`.

---

## 1. Tujuan, Scope & Non-Goals

- **Tujuan:** Membangun pemilik state counter kategori zero-heap (`SortingCounters`) dengan kontrak bersama `hardware::SortingCountersSnapshot`, satu jalur konsumsi `CycleOutcome` tunggal bersama `SortingEventLogger` (`SortingOutcomePipeline`) tanpa competing consumer, dan sinkronisasi tampilan lokal OLED (`syncDisplayIfAllowed`) yang mematuhi pembatasan timing Option A.
- **File Baru / Terdampak:**
  - Baru: `code_hardware/include/application/SortingCounters.hpp`
  - Baru: `code_hardware/src/application/SortingCounters.cpp`
  - Baru: `code_hardware/include/application/SortingOutcomePipeline.hpp`
  - Baru: `code_hardware/src/application/SortingOutcomePipeline.cpp`
  - Baru: `code_hardware/test/native/test_counters/` (`Oracle.hpp`, `Behavior.hpp`, `Integration.hpp`, `test_main.cpp`)
  - Modifikasi minimal: `code_hardware/platformio.ini` (hanya menambah `+<application/SortingCounters.cpp> +<application/SortingOutcomePipeline.cpp>` pada `[env:native]` `build_src_filter`; seluruh section ESP32 tetap identik byte-per-byte dengan `10b/final` & `11/final`!)
  - Evidence & laporan: `artifact/013-stage-12-counters/`
- **Non-Goals (Sengaja Tidak Diubah):**
  - Tidak mengubah `OrangeSorter.{hpp,cpp}`, `SortingEventLogger.{hpp,cpp}`, `Display.{hpp,cpp}`, `SortingRecord.hpp`, `Logger.hpp`, `main.cpp`, `Pins.hpp`, `HardwareConfig.hpp`, `SystemConfig.hpp`, `BlynkConfig.hpp`, `simulasi_opengl/`, BOM 19/19, GPIO/wiring, atau arsip `final/` sebelumnya.
  - Tidak membuat generic event bus, observer framework, persistent NVS/EEPROM storage lintas reboot, WiFi/NTP (Stage 13), Blynk (Stage 14), offline queue (Stage 15), atau arming/flashing.

---

## 2. Arsitektur & Semantik Kontrak

### A. Pemilik Counter (`SortingCounters`)
- Menggunakan `hardware::SortingCountersSnapshot` (`mentahCount`, `setengahMatangCount`, `matangCount`, `invalidCount`) sebagai kontrak bersama tunggal untuk OLED lokal dan Blynk Stage 14.
- `snapshot()` mengembalikan **by-value immutable copy** (`hardware::SortingCountersSnapshot`), sehingga repeated reads selalu identik dan caller tidak pernah dapat memutasi state internal.
- **Validasi Identitas Siklus & Anti-Duplikasi:**
  - Setiap input wajib lolos `validateEventRecord(event)` (Stage 11 single source of truth).
  - Pelacakan monotonicity modular `uint32_t` (`delta = cycleId - lastSeenCycleId_`): `delta == 0` → `CounterError::DuplicateCycle`; `delta > INT32_MAX` → `CounterError::StaleOrOutOfOrderCycle`; mendukung rollover `UINT32_MAX -> 1` (`1 - UINT32_MAX = 2 <= INT32_MAX`).
  - Input yang ditolak (`InvalidEvent`, `DuplicateCycle`, `StaleOrOutOfOrderCycle`, `CounterOverflow`) **tidak memutasi** `snapshot_`, tidak memutasi `lastSeenCycleId_`, dan tidak memutasi diagnostik.
- **Aturan Increment Eksplisit (Kejujuran Fisik & Semantik):**
  - **Category increment (`Mentah` / `SetengahMatang` / `Matang`)** HANYA terjadi apabila:
    1. `event` valid (`validateEventRecord == Ok`),
    2. `event.openAccepted && event.chamberExit` (**confirmed chamber exit** yang sah dan terkait dengan `cycleId` ini),
    3. `event.hasRoute && event.hasGuideCommandDeg` dengan `targetBin` routable (`W1_Mentah` / `W2_SetengahMatang` / `W3_Matang`), konsisten 1-to-1 dengan `maturity` (`Mentah` / `SetengahMatang` / `Matang`), dan `servoS2AngleDeg` cocok dengan `*SortingActuator::angleForBin(targetBin)` dalam toleransi `0.05°`.
  - **Pemisahan Diagnostik Kejujuran:**
    - `Success`: kategori bertambah `+1`, `completedSuccessCycles++`, `confirmedExitCycles++`.
    - **`Fault` SETELAH confirmed exit** (`disposition == Fault && openAccepted && chamberExit && valid routable target & guide angle`): buah sudah dikonfirmasi keluar ruang ukur pada jalur `targetBin` yang sah → kategori bertambah `+1` tepat sekali (mencegah kehilangan hitungan), **`faultAfterExitCycles++`**, `confirmedExitCycles++`, **`completedSuccessCycles` TIDAK bertambah**, dan **`invalidCount` TIDAK bertambah**. (Jika secara tak terduga `Fault` dengan `chamberExit` memiliki `guideCommandDeg` yang tidak sesuai `angleForBin(targetBin)`, fail-closed masuk `invalidCount` + `faultAfterExitCycles++`!)
    - **`Rejected` atau `Fault` SEBELUM confirmed exit** (`chamberExit == false`, termasuk klasifikasi sukses tanpa exit, timeout, invalid echo, interlock/stop sebelum exit): **`invalidCount++`**, **`rejectedOrFaultBeforeExitCycles++`**, kategori `W1/W2/W3` **TIDAK** bertambah.
    - `CounterUpdate::physicalArrivalConfirmed` selalu `false` (tidak ada sensor bin fisik; target bin & chamber exit bukan bukti landing wadah).
- **Counter Overflow Protection:**
  - Bila bucket target sudah `UINT32_MAX`, `apply()` mengembalikan `CounterError::CounterOverflow`, mempertahankan nilai pada `UINT32_MAX` (nol silent wrap-around ke `0`), tidak memajukan `lastSeenCycleId_`, dan menandai `overflowDetected_ = true`.
- **`reset()`:** mereset `snapshot_`, `hasSeenCycle_`, `lastSeenCycleId_`, dan seluruh diagnostik ke nol secara eksplisit untuk sesi baru. Tidak ada persistensi lintas reboot/power loss.

### B. Single-Consumer Outcome Pipeline (`SortingOutcomePipeline`)
- Mengomposisikan `SortingCounters` dan `SortingEventLogger` (Stage 11 utuh tanpa modifikasi) di belakang satu jalur konsumsi outcome tunggal (`poll(OrangeSorter&)` dan `ingest(const CycleOutcome&)`).
- **Jaminan Backpressure & Zero Competing Consumer:**
  - Hanya `SortingOutcomePipeline::poll()` yang memanggil `sorter.takeOutcome()`.
  - Urutan ketat pada `poll(OrangeSorter&)`:
    1. Validasi `EventLoggerConfig` (`maxBytesPerPump > 0`, `format` valid) → `InvalidConfig` tanpa menyentuh `sorter`.
    2. Jika `logger_.hasPending()`: panggil `logger_.pump()` saja! Counter **tidak disentuh** (zero double-count pada logger retry / partial write / unavailable / `SinkError`), dan `sorter.takeOutcome()` **tidak dipanggil** (backpressure FSM tetap utuh!).
    3. Jika `!sink_.bound() || !sink_.ready(sink_.context)` → `SinkUnavailable` tanpa menyentuh `sorter`.
    4. Jika `sink_.availableForWrite(sink_.context) == 0u` → `PartialWrite` tanpa menyentuh `sorter`.
    5. Jika `emitCsvHeaderFirst && CsvRow && !logger_.headerEmitted()` → `logger_.queueCsvHeader()` + `logger_.pump()` tanpa menyentuh `sorter`.
    6. Barulah panggil `sorter.takeOutcome()`; jika kosong → `Ok` (idle).
    7. Jalankan `ingest(*outcome)`:
       - Petakan `mapOutcomeToEventRecord(*outcome, event)` → jika invalid, tolak tanpa memutasi counter/logger.
       - Verifikasi `counters_.checkCandidate(event)` (termasuk duplicate/stale/out-of-order & overflow check) sebelum mutasi.
       - Jika `DuplicateCycle` atau `StaleOrOutOfOrderCycle`: tolak secara atomik (baik counter maupun logger tidak dimutasi!).
       - Jika `CounterOverflow`: tandai `overflowDetected`, tidak memutasi counter (tetap tersaturasi `UINT32_MAX`), dan tetap mencatat hasil eksplisit pada `PipelineStepResult` (counterError = `CounterOverflow`; outcome tetap di-accept & di-pump ke logger agar audit error keluar ke Serial atau bila logger menolak, keduanya dilaporkan jujur!).
       - Jika `CounterError::Ok`: panggil `logger_.accept(*outcome)` terlebih dahulu; hanya bila `logger_.accept()` sukses (`Ok`), panggil `counters_.apply(event)`, simpan `lastEvent_ = event`, naikkan `snapshotVersion_`, set `displayDirty_ = true`, lalu panggil `logger_.pump()` (bounded `<= maxBytesPerPump` bytes).
- **Keterjaminan Konsistensi:**
  - Counter dan logger selalu menerima data yang sama persis dari satu outcome.
  - Apabila `logger_.pump()` menghasilkan `PartialWrite`, `SinkUnavailable`, atau `SinkError`, counter sudah tepat diperbarui sekali dan tidak akan pernah bertambah ulang selama berapa pun jumlah retry `poll()`/`pump()`.
  - `resetSession()` mereset `counters_`, `logger_`, `lastEvent_`, `snapshotVersion_`, dan `displayDirty_` secara atomik bersama.

### C. Local OLED Synchronization (`syncDisplayIfAllowed`)
- Mempertahankan `hardware::Display` sebagai read-only renderer (zero perubahan pada `Display.{hpp,cpp}`).
- Mematuhi timing Option A (`~92 ms` I²C OLED flush tidak boleh dijalankan pada tick kontrol sensitif):
  - `syncDisplayIfAllowed(Display&, SystemState, bool isOnline, bool& outFlushed)` HANYA memanggil `display.showSortingSummary(lastEvent_->record, counters_.snapshot(), isOnline)` bila `displayDirty_ == true && lastEvent_.has_value()` DAN `sorterState` berada pada fase quiescent (`SystemState::Idle`, `SystemState::Hold`, atau `SystemState::Fault`).
  - Pada seluruh fase aktif (`Uninitialized`, `FruitDetected`, `Measuring`, `Classifying`, `PositioningGuide`, `GuideSettling`, `ReleasingFruit`, `WaitingSettle`, `ClosingGate`, `WaitingClearance`, `ReturningGuide`, `LoggingAndReset`), fungsi langsung kembali `DisplayError::Ok` dengan `outFlushed = false`, 0 transaksi I²C, dan mempertahankan `displayDirty_ = true` hingga FSM tenang.
  - Kegagalan `Display` (`NotInitialized`, `DeviceNotFound`, `RenderFailed`) mengembalikan error jujur, mempertahankan `displayDirty_ = true`, dan tidak pernah mengganggu counter atau logger.
  - `displayView()` menyediakan snapshot immutable `{lastEvent, counters, snapshotVersion, displayDirty}` yang sama persis untuk OLED lokal dan integrasi Blynk Stage 14 nantinya.

---

## 3. Matriks Pengujian & Mutasi Terarah (`STD-TEST-01`–`08`)

- **Pengujian Wajib:**
  - Exhaustive domain test: seluruh 9 kombinasi `(Maturity × Size)` × seluruh `CycleDisposition` (`Success`, `Rejected`, `Fault` sebelum exit, `Fault` setelah exit, `Fault` exit tanpa `commandedOpen`) dibandingkan langsung terhadap **independent reference counter oracle**.
  - Classification success tanpa exit, timeout, invalid echo, rejected, fault sebelum exit, fault setelah exit (termasuk variasi `commandedOpen` & sudut S2 mismatch).
  - Duplicate event, stale `cycleId`, out-of-order `cycleId`, sequence ID rollover (`UINT32_MAX -> 1`), repeated outcome consumption.
  - Counter overflow boundary (`UINT32_MAX - 1 -> UINT32_MAX` PASS; `UINT32_MAX -> CounterOverflow` saturated tanpa wrap) untuk keempat bucket (`Mentah`, `SetengahMatang`, `Matang`, `Invalid`).
  - Logging backpressure (unavailable, TX full, partial write 1-byte/chunked, `SinkError`, repeated retry, two-cycle pending) membuktikan counter tidak pernah bertambah ulang.
  - Reset & restart semantics, repeated snapshot reads & immutability, OLED snapshot consistency (exact 8-row OLED match vs `counters.snapshot()`, Option A active-phase deferral, `Display` failure non-interference).
  - Fixed-seed randomized sequence (≥ 2,000 steps, seed tetap `0xEC010012`) dengan mix Success/Rejected/Fault/Duplicate/Stale/Backpressure/Retry/Rollover/Reset diverifikasi step-by-step terhadap independent reference oracle.
  - Integration tests end-to-end dengan `OrangeSorter` (Stage 10B), `SortingEventLogger` (Stage 11), dan `Display` (Stage 3) aktual (termasuk 15+ buah campuran berturut-turut, fault setelah exit nyata di `ClosingGate`/`WaitingClearance`, backpressure + partial write + OLED flush di `Idle`/`Fault`).
- **Mutasi Terarah (≥ 14 mutasi non-ekuivalen):**
  1. Increment kategori sebelum confirmed exit (`!event.chamberExit` diabaikan)
  2. Duplicate increment (`delta == 0` diterima)
  3. Increment ulang saat logger retry (`poll()` tidak berhenti saat `logger_.hasPending()`)
  4. Salah kategori (`Mentah` dipetakan ke `setengahMatangCount` atau `Matang` ke `mentahCount`)
  5. Invalid event diterima (`validateEventRecord != Ok` diabaikan)
  6. Timeout (`Fault` + `Timeout` + `!chamberExit`) dianggap exit / kategori valid
  7. Stale / out-of-order event diterima (`delta > kHalfU32` diabaikan)
  8. Counter overflow tidak ditangani (wrap ke `0` alih-alih `CounterOverflow` / saturasi)
  9. Competing / premature outcome consumption (`takeOutcome()` dipanggil saat TX buffer penuh)
  10. Snapshot tidak konsisten / tidak menyertakan `invalidCount` atau `lastEvent` tidak diperbarui bersama counter
  11. Fault setelah exit diperlakukan keliru (dibuang ke `invalidCount` atau tidak dicatat `faultAfterExitCycles`)
  12. Fault setelah exit diklaim sebagai `completedSuccessCycles`
  13. OLED flush dijalankan pada fase kritis (melanggar Option A, mis. saat `Measuring` / `ReleasingFruit`)
  14. `resetSession()` lupa mereset counter atau logger

---

## 4. Verification Gate

1. TDD RED (`test_counters` gagal sebelum implementasi) → TDD GREEN.
2. Full native regression (`218` baseline + seluruh test Stage 12).
3. Full ASan/UBSan (`verify_native_sanitizers.sh`).
4. Targeted Stage 12 mutation suite (`check-12-mutations.py`).
5. 10/10 ESP32 builds + `ZERO_HEAP_OBJ_OK` + `DISARMED_ELF_ISOLATION_OK`.
6. Fresh independent read-only code review (`research` subagent), remediasi jika ada temuan material, dan re-verifikasi revisi final oleh reviewer.
7. Simpan laporan, matriks, evidence, dan checksum pada `artifact/013-stage-12-counters/`, perbarui `artifact/README.md` & `11-requirements-traceability.md`, berhenti dengan status `READY FOR LOCAL REVIEW` (tanpa membuat `final/`).
