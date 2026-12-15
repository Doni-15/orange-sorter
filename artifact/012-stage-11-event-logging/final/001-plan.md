# Stage 11 — Per-Fruit Event Logging Implementation Plan

**Waktu:** `2026-12-13T16:20:00+07:00` (WIB)  
**Agent / Runtime:** Antigravity CLI (`agy`) · Native inline execution  
**Status:** `APPROVED FOR LOCAL IMPLEMENTATION` (otorisasi lokal Doni berdasarkan `STD-DEV-01`, tanpa perubahan arsitektur material pada FSM `OrangeSorter`, `SortingRecord`, atau `main.cpp`).  
**Baseline:** `Doni-15/orange-sorter`, branch `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`. Stage 0–9 & 10A–10B `LOCAL ACCEPTED AND ARCHIVED`. Baseline regresi: **203/203** native & ASan/UBSan PASS, **10/10** ESP32 builds PASS. Production timing gate `OPEN`, firmware produksi `DISARMED`.

---

## 1. Tujuan, Scope & Non-Goals

- **Tujuan:** Membangun modul zero-heap, fixed-size, non-blocking `SortingEventLogger` untuk memetakan `CycleOutcome` Stage 10B menjadi `SortingEventRecord` (memuat `models::SortingRecord` + diagnostic metadata terpisah), memvalidasi integritas data secara fail-closed, memformat baris CSV deterministik & event line manusiawi, dan mengeluarkan output secara bounded/incremental melalui `SerialOutputPort` tanpa mengganggu jadwal kritis FSM.
- **File Baru / Terdampak:**
  - Baru: `code_hardware/include/application/SortingEventLogger.hpp`
  - Baru: `code_hardware/src/application/SortingEventLogger.cpp`
  - Baru: `code_hardware/test/native/test_event_logging/` (`Oracle.hpp`, `Behavior.hpp`, `Integration.hpp`, `test_main.cpp`)
  - Modifikasi minimal: `code_hardware/platformio.ini` (hanya menambah `+<application/SortingEventLogger.cpp>` di `[env:native]` `build_src_filter`; section ESP32 tetap identik dengan Stage 10A/10B!)
  - Evidence & laporan: `artifact/012-stage-11-event-logging/`
- **Non-Goals (Sengaja Tidak Diubah):**
  - Tidak mengubah kontrak `OrangeSorter.{hpp,cpp}`, `SortingRecord.hpp`, `Logger.hpp`, `main.cpp`, `Pins.hpp`, `HardwareConfig.hpp`, `SystemConfig.hpp`, `BlynkConfig.hpp`, driver Stage 1–5, Stage 10A, `simulasi_opengl/`, atau dependency ESP32.
  - Tidak mengimplementasikan counter (Stage 12), WiFi/NTP (Stage 13), Blynk telemetry (Stage 14), offline persistent ring buffer (Stage 15), atau arming/flashing.

---

## 2. Arsitektur & Semantik Kontrak

### Pemisahan Mandatory PAS Fields vs Diagnostic Metadata
- `SortingEventRecord` membungkus:
  - **Mandatory PAS Record (`models::SortingRecord record`):** `sequenceId` (= `cycleId`), `uptimeMs`, `timestampIso` (selalu `""` sebelum Stage 13 — tidak mengarang NTP), `measurement`, `classification`, `servoS2AngleDeg` (`*guideCommandDeg` bila ada, **`quiet_NaN()`** bila absen agar tidak menyamar menjadi `0.0°` W2 dan agar `Display` menampilkan `--`), `gateReleased` (`commandedOpen && chamberExit`), `syncedToCloud` (`false`).
  - **Diagnostic Metadata eksplisit:** `disposition`, `reason`, `attemptId`, `hasMeasurement`, `hasColor`, `hasSize`, `hasClassification`, `hasRoute`, `hasGuideCommandDeg`, `openAccepted`, `commandedOpen`, `chamberExit`, `provenance`, `modelVersion`, `timeMode = "UPTIME_MS"`.
- **Aturan Kejujuran Semantik:**
  - `Success` mewajibkan `reason == None`, `attemptId != 0`, `measurement` lengkap & finite/positif (`rawDistanceMm`, `estimatedDiameterMm`) dengan valid provenance, `labels` valid (3 kelas maturity × 3 kelas size, valid `modelVersion` bukan `"UNINITIALIZED"`), `route` konsisten 1-to-1 dengan aturan bisnis Stage 9 (`Mentah->W1`, `SetengahMatang->W2`, `Matang->W3` + grade `Ekonomis/Standar/Premium/NotApplicable`) serta provenance/version cocok, `guideCommandDeg` finite dan cocok dengan `SortingActuator::angleForBin(targetBin)`, serta `openAccepted && commandedOpen && chamberExit`.
  - `Rejected` / `Fault` mewajibkan `reason != None`; setiap payload opsional yang hadir divalidasi ketat (partial/corrupted/NaN/Inf/invalid-enum/mismatched-ID ditolak sebagai `InvalidOutcome`). Tidak pernah menyamakan `Fault` atau `Rejected` dengan `Success`.
  - `servo_s2_cmd_deg` adalah sudut perintah mekanis (bukan measured physical angle). `target_bin` adalah target logis (bukan bukti landing fisik). `chamber_exit` adalah konfirmasi keluar ruang ukur (bukan arrival wadah).

### Skema CSV Deterministik (24 Kolom, Zero-Heap, RFC-4180 Escaping)
```text
cycle_id,attempt_id,uptime_ms,time_mode,disposition,reason,r,g,b,c,raw_dist_mm,diameter_mm,diameter_cm,size_cat,maturity_cat,business_grade,target_bin,servo_s2_cmd_deg,open_accepted,commanded_open,chamber_exit,profile_id,cal_origin,model_version
```
- Field opsional yang tidak tersedia dicetak **kosong (`""`)**, bukan `0` atau `0.00`.
- Konversi satuan eksak: `diameter_cm = estimatedDiameterMm / 10.0f` (`%.2f`), `raw_dist_mm` & `diameter_mm` (`%.2f`), `servo_s2_cmd_deg` (`%.1f`).
- Escaping CSV RFC-4180 diterapkan pada field tekstual (`model_version`): bila mengandung `,`, `"`, `\r`, atau `\n`, dibungkus `"..."` dengan penggandaan `""` (menolak control character non-printable lain atau string tak tervalidasi bila perlu).
- **Zero silent truncation:** bila kapasitas buffer tidak cukup (termasuk `'\n'` dan `'\0'`), `buf[0] = '\0'`, `outLen = 0`, return `EventLogError::BufferTooSmall`.

### Timing, Bounded Incremental Flush & Ownership Backpressure
- `SerialOutputPort`: `{context, ready, availableForWrite, writeBytes}` (tanpa framework generik; helper Arduino `#ifdef ARDUINO` opsional tanpa dipanggil `main.cpp`).
- `SortingEventLogger`:
  - Fixed-size buffer `char payload_[kMaxPayloadBytes]` (`384` bytes, stack/member statis — zero heap).
  - `maxBytesPerPump` terikat (default `32` bytes per `pump()` call, tidak pernah menulis lebih dari `min(remaining, min(availableForWrite(), maxBytesPerPump))`).
  - `accept(outcome)`: menolak `Busy` bila `hasPending()`, menolak `DuplicateCycle` bila `cycleId` duplikat/replay dalam horizon modular `< 2^31` (mendukung rollover `UINT32_MAX -> 1`), memvalidasi & memformat sebelum mengisi `pending_`.
  - `pump()`: bila `!ready()` → `SinkUnavailable`; bila `availableForWrite() == 0` → `PartialWrite` (tanpa menulis); bila partial write `0 < n < chunk` → majukan cursor `written_ += n` → `PartialWrite`; bila `n == 0 || n > chunk` → `SinkError` (pending tetap ditahan untuk diagnosis atau `discardPending()` eksplisit); bila `written_ == length_` → bersihkan `pending_` → `Ok`.
  - `pollFrom(OrangeSorter& sorter)`: bila `hasPending()`, lanjutkan `pump()` **tanpa memanggil `sorter.takeOutcome()`** (mempertahankan backpressure FSM); bila `!hasPending()`, periksa `sink.ready() && sink.availableForWrite() > 0` **sebelum** memanggil `sorter.takeOutcome()` sehingga outcome tidak pernah diambil dari `OrangeSorter` saat sink tidak siap!
  - Tidak ada persistent queue lintas reboot/power loss (Stage 15 tetap terpisah).

---

## 3. Matriks Skenario & Mutasi Terarah (`STD-TEST-02`–`08`)

- **Skenario Wajib:**
  - Semua 9 kombinasi `(Maturity × Size)` valid pada `Success` vs independent golden-record oracle + independent RFC-4180 CSV parser round-trip.
  - `Rejected` & `Fault` outcomes (tanpa measurement, dengan measurement, dengan labels/route, dengan `guideCommandDeg`, dengan `openAccepted/commandedOpen/chamberExit`).
  - Missing/partial measurement, invalid enum (`Maturity`, `Size`, `TargetBin`, `BusinessGrade`, `Disposition`, `Reason`, `CalibrationOrigin`), missing/mismatched metadata (`modelVersion`, `provenance`, `attemptId`, `targetBin`/`grade` mismatch).
  - Stale record (`validateEventRecord`), reused output buffer (verifikasi cleared pada error).
  - Numeric extremes (`UINT32_MAX`, `65535`, min/max float), `NaN` & `±Infinity`, `uint32_t` timestamp & cycleId rollover (`UINT32_MAX -> 1`).
  - Exact buffer boundary (`required + 1` PASS, `required` FAIL `BufferTooSmall` + buffer cleared), buffer 0 / nullptr, truncation check.
  - CSV RFC-4180 escaping (`model_version` berisi koma, tanda kutip ganda, newline) & deterministic formatting.
  - Serial unavailable, buffer penuh (`availableForWrite == 0`), partial write (1-byte / chunked), sink error (`write == 0` atau `write > chunk`), repeated retry hingga selesai, backpressure (`Busy` dan `pollFrom` tidak menarik `takeOutcome()` saat sink penuh/pending), duplicate outcome rejection, `discardPending()` & `resetSession()`.
  - Integrasi penuh dengan `OrangeSorter` nyata (`CycleOutcome` → `SortingEventLogger::pollFrom()` → CSV + event line) + verifikasi invariant bahwa logger tidak mengubah keputusan sortir, tracker, actuator, atau classifier.
- **Mutasi Terarah (12+ mutasi non-ekuivalen):**
  1. Field ordering CSV salah (tukar kolom `g`/`b` atau `diameter_mm`/`diameter_cm`)
  2. Konversi `mm -> cm` salah (`* 10.0f` atau tanpa `/ 10.0f`)
  3. Missing field di CSV row
  4. Invalid record diterima (`complete == false` atau `NaN` diameter atau `cycleId == 0`)
  5. `Fault` / `Rejected` dianggap `Success` (atau `Success` dengan `reason != None` diterima)
  6. `TargetBin` / `gateReleased` mengklaim `chamberExit` atau physical landing tanpa `chamberExit`
  7. Stale/mismatched metadata (`modelVersion` / `provenance` / `attemptId` diabaikan)
  8. Duplicate `cycleId` diterima
  9. Truncation dianggap `Ok`
  10. Output failure (`n == 0` atau `!ready()`) diabaikan sebagai `Ok`
  11. Outcome dilepas (`takeOutcome()` dipanggil) sebelum sink siap atau `pending_` dihapus sebelum `written_ == length_`
  12. Absent `guideCommandDeg` diformat menjadi `0.0` alih-alih kosong

---

## 4. Verification Gate

1. TDD RED (`test_event_logging` gagal sebelum implementasi) → TDD GREEN.
2. Full native regression (`203` baseline + seluruh test Stage 11).
3. Full ASan/UBSan (`verify_native_sanitizers.sh`).
4. Targeted Stage 11 mutation suite (`check-11-mutations.py`).
5. 10/10 ESP32 builds (`esp32doit-devkit-v1`, `smoke_01..08`, `timing_10a`) + ELF disarmed verification.
6. Fresh independent code review via native read-only subagent `research`.
7. Simpan laporan, matriks, evidence, dan checksum pada `artifact/012-stage-11-event-logging/`, perbarui `artifact/README.md` & `11-requirements-traceability.md`, berhenti dengan status `READY FOR LOCAL REVIEW` (tanpa membuat `final/`).
