# Stage 10B — Targeted Remediation, Verification & Independent Review Report

**Waktu:** `2026-12-13T16:02:22+07:00` (WIB)  
**Agent / Runtime:** Antigravity CLI (`agy`) · Main Agent (native inline execution) + Fresh Read-Only Subagent (`research`, conversation `95b1056d-9381-47f9-9d1e-672bd80cddad`)  
**Stage & Jenis Pekerjaan:** Stage 10B — Targeted Remediation, Full Regression/Sanitizer/Mutation/Build Gate & Fresh Independent Review  
**Status:** `VERIFIED (LOCAL) — READY FOR LOCAL ACCEPTANCE` (Belum diarsipkan ke `10b/final/`; menunggu local acceptance eksplisit Doni). Stage 10 keseluruhan `PARTIAL`, production timing gate `OPEN`, firmware produksi `DISARMED`, Stage 10C `PENDING`, Stage 11 `NOT STARTED`.

---

## 1. Baseline, Keputusan & Scope

- **Repository:** `Doni-15/orange-sorter`, branch `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`.
- **Persetujuan Doni (`APPROVE STAGE 10B REMEDIATION`):**
  1. **Opsi 1 — Aditif (`closedAllowanceMs + downstreamClearanceMs`):** Titik awal interval pertama adalah timestamp `S1 commanded-closed` (`stateSinceMs_` saat masuk `WaitingClearance` atau `Rehome::Guide`, **bukan** physical closed feedback), dilanjutkan `downstreamClearanceMs` sesudah `closedAllowanceMs` terpenuhi; validasi anti-overflow `p.closedAllowanceMs < p.motionTimeoutMs && p.downstreamClearanceMs < p.motionTimeoutMs - p.closedAllowanceMs` di `validPolicy()`.
  2. **Minor terfokus:** `M1`, `M2`, `M3`, `M5` diterapkan beserta regression test; `M4` tetap fail-closed.
  3. **Eksekusi:** Native inline oleh main agent (Tasks 1–4) + 1 fresh read-only subagent `research` untuk independent review.
- **Skills yang digunakan (native AGY):** `using-superpowers`, `executing-plans`, `systematic-debugging`, `test-driven-development`, `requesting-code-review`, `receiving-code-review`, `verification-before-completion`.
- **File terdampak (tepat 7 file kode/test, 100% dalam scope yang disetujui):**
  - `code_hardware/include/application/OrangeSorter.hpp` (`M3` hapus param tak terpakai private `decisionReady()`, tambah private `rehomeCanHold()`, komentar API `tick()`; **public API tidak berubah**)
  - `code_hardware/src/application/OrangeSorter.cpp` (perbaikan `C1–C3`, `I1–I4`, Opsi 1 Aditif, `M1–M2`, `M5`, plus penutupan 3 Important + 2 minor priority corners dari fresh review Pass 2)
  - `code_hardware/test/native/test_sorting_fsm/{Fixture,Behavior,Sequences,Integration}.hpp`, `test_main.cpp`
  - Dokumentasi/evidence: `artifact/011-stage-10-sorting-fsm/evidence/10b-rem-*`, laporan ini, `artifact/README.md`, `code_hardware/docs/11-requirements-traceability.md`.
- **File sengaja TIDAK diubah (Non-Goals):** `code_hardware/src/main.cpp` (identik Git HEAD), `code_hardware/platformio.ini` (ESP32 sections & dependency locks identik 10A), `include/config/*`, driver Stage 1–5 (`src/hardware/*`, `src/calibration/*`), `CooperativeAcquisition`, `UltrasonicSampler`, `FruitPresenceTracker`, `MeasurementAcquisition`, `ClassificationAdmission`, `src/classification/*`, `simulasi_opengl/*`, historical Codex evidence (`10b-*.txt`, `10b-source.sha256`, `check-10b-mutations.py`), dan seluruh arsip `final/` diterima.

---

## 2. Ringkasan Remediasi & Bukti TDD RED → GREEN

### Pass 1 — Penutupan Seluruh Temuan Review Awal (`C1–C3`, `I1–I5`, `Opsi 1`, `M1–M3`, `M5`)
- **RED evidence:** [10b-rem-tdd-red.txt](evidence/10b-rem-tdd-red.txt) (`EXIT=1`, 9/33 test gagal tepat pada assertion defect: `C1`, `C2`, `C3`, `I1`, `I2`, `I3`, `I4`, Opsi 1 Aditif, dan `M1`).
- **GREEN & perubahan utama:**
  - `C1` (`OrangeSorter.cpp:475-486`): `FruitDetected` memisahkan `!gateClosed() || !guideAt(kStandby)` → `Fault / Interlock`, `!fruitLive(now)` → `Hold / Presence`, dan `!p.drainPresence(p.context)` → `Fault / Sensor`.
  - `C2` (`OrangeSorter.cpp:165-169, 255-259, 275-279, 378-380`): `rehomeCanHold()` memastikan interupsi selama `rehome()` aktif (`GateClosing`/`Guide`/`GuideReturning`) atau ketika S1/S2 berada di posisi tidak aman masuk `Fault` (menahan last PWM via `holdCommand()` tanpa detach, wajib recovery eksplisit), bukan `Hold`.
  - `C3` (`OrangeSorter.cpp:550-556, 573-579, 588-595, 622-628`): `Classifying` Tick 2, `PositioningGuide`, `GuideSettling`, dan `ReleasingFruit` menjalankan `checkMotionWindow()` sebelum bertindak atas `!decisionReady()`, sehingga overrun `>4.000 µs`, `stop`, `hardwareFault`, atau deadline tidak pernah tertutupi oleh `Hold / Classification` atau `Interlock`.
  - `I1` (`OrangeSorter.cpp:704-710, 721, 737, ...`): satu basis waktu monotonic `millis()`/`micros()` di seluruh FSM; parameter `tick(uint32_t)` dipertahankan untuk kompatibilitas kontrak tanpa menyebabkan elapsed-time underflow dari argumen basi.
  - `I2` (`OrangeSorter.cpp:300-301`): `stateSinceMs_ = millis()` di-reset saat masuk `Rehome::GateClosing`, mencegah spurious timeout saat recovery dari S1 terbuka penuh (`90° → 0°`).
  - `I3` (`OrangeSorter.cpp:713, 719-729`): `Fault` drain memeriksa `hold.allowsWire()` sebelum memanggil `p.poll()` dan segera memanggil `p.abandon()` bila holding tidak valid atau post-poll terjadi `Overrun`.
  - `I4` (`OrangeSorter.cpp:418-420`): `cycle_.guideCommandDeg` dicatat tepat sesudah `guide.tick()` sebelum `checkMotionWindow()` (simetris dengan `advanceGate():445`).
  - `Opsi 1 Aditif` (`OrangeSorter.cpp:31-46, 319-324, 663-668`): validasi anti-overflow `closedAllowanceMs < motionTimeoutMs && downstreamClearanceMs < motionTimeoutMs - closedAllowanceMs` dan `openAllowanceMs < releaseTimeoutMs && holdMs < releaseTimeoutMs - openAllowanceMs`; interval aditif diterapkan pada `WaitingClearance` dan `Rehome::Guide`, dengan komentar eksplisit bahwa anchor adalah `S1 commanded-closed` (bukan physical closed) dan verifikasi rollover `uint32_t`.
  - `I5`: penguatan PWM ledger penuh pada `Fixture::step()` (keduanya `kGatePin` & `kGuidePin`, semua state), validasi penuh setiap `CycleOutcome` pada random trace (28 outcome tervalidasi), 36 timed state-seeded sequences (>140 ms melewati idle 61 ms & debounce pada 12 fase), test `gateClearanceMs`, `begin()` pending-`outcome_` backpressure, `S04a` open-fail + marker rollback, `S09`, `S11`, serta integrasi `Fault`-drain & zero-Wire `abandon()` menggunakan `CooperativeAcquisition` + `ColorSensor` + `UltrasonicSampler` nyata.
  - `M1, M2, M3, M5`: fail-fast `!gate.isMoving()` di `advanceGate()`, helper seragam `classifyFaultReason()` (`Actuator > Stop > Timeout > Timing > Interlock`), hapus parameter tak terpakai `decisionReady()`, dan `!guideAt(kStandby)` pada `Measuring`. `M4` tetap fail-closed.

### Fresh Independent Review (`95b1056d-9381-47f9-9d1e-672bd80cddad`) & Pass-2 Fix Pass
Fresh read-only subagent `research` mengonfirmasi **seluruh 14 item Pass 1 (`C1–C3`, `I1–I5`, `Opsi 1`, `M1–M5`) berstatus `FIXED` / `RETAINED` dengan 0 Critical defects**, lalu menemukan **3 temuan Important sudut-kasus + 3 minor kecil** yang langsung diverifikasi dan ditutup dalam satu fix pass TDD RED→GREEN:

1. **Pass-2 Imp #1 (`OrangeSorter.cpp:362-366`):** `processPresence()` saat `unexpectedEmpty` bersamaan dengan hilangnya route S1/S2 (`F05`) kini memeriksa `holdSafe = gateClosed() && io_->guide.isReady()`, masuk `Fault / Interlock` jika route hilang (bukan `Hold / Presence`).
2. **Pass-2 Imp #2 (`OrangeSorter.cpp:165-171`):** `rehomeCanHold()` kini memeriksa `io_->gate.state() == GateState::Detached || gateClosed()` (serta `guideAt(kStandby)` atau unready pada sudut standby), sehingga S1 dalam `GateState::Fault` akibat route hilang tidak pernah masuk `Hold`.
3. **Pass-2 Imp #3 (`OrangeSorter.cpp:515-525, 735-765, 785-792`):** Setiap `TickTiming::Overrun` pada transisi `Measuring -> Fault` (gap `>10.000 µs` maupun poll/tick `>8.000 µs`) langsung memanggil `p.abandon(p.context)` bila `p.active()`, mencegah tick `Fault` berikutnya memanggil `p.poll()` setelah overrun; ditambah test untuk post-poll `Fault`-drain overrun (`8.001 µs`).
4. **Pass-2 Minor 1–3:** Penyeragaman `classifyFaultReason()` di `GuideSettling:596` & `tick():735`, one-shot `refuseDrainOnce` pada `C1c`, assertion wajib `TEST_ASSERT_TRUE(out.has_value())` di `Sequences.hpp:153`, serta komentar API `tick(uint32_t)` di `OrangeSorter.hpp:111`.
- **Pass-2 RED evidence:** [10b-rem-pass2-red.txt](evidence/10b-rem-pass2-red.txt) (`EXIT=1`, 3/3 test Important Pass 2 gagal tepat pada bug target).
- **Final GREEN evidence:** [10b-rem-tdd-green.txt](evidence/10b-rem-tdd-green.txt) (`EXIT=0`, **36/36 PASS**, `edges=30, transition pairs=50`).

---

## 3. Actual Verification Gates & Evidence Matrix

Semua gate berikut dijalankan **fresh** pada revisi final (`10b-rem-source.sha256`), terpisah dari historical evidence Codex:

| Gate | Command Aktual | Exit | Hasil Aktual | Evidence |
|---|---|---:|---|---|
| TDD RED (Pass 1 & Pass 2) | `pio test -d code_hardware -e native -f native/test_sorting_fsm -v` | `1` / `1` | Pass 1: 9 failures tepat pada defect; Pass 2: 3 failures tepat pada 3 Important | [10b-rem-tdd-red.txt](evidence/10b-rem-tdd-red.txt) · [10b-rem-pass2-red.txt](evidence/10b-rem-pass2-red.txt) |
| TDD GREEN (`test_sorting_fsm`) | `pio test -d code_hardware -e native -f native/test_sorting_fsm -v` | `0` | **36/36 PASS** (`46.810` exhaustive, `32×1.000` random seed `0xEC010010` dengan `28` outcome tervalidasi, `36/36` timed state-seeded sequences, `1.000` stress cycles, real `CooperativeAcquisition` nominal/NACK/stop/hwFault, `edges=30`, `pairs=50`) | [10b-rem-tdd-green.txt](evidence/10b-rem-tdd-green.txt) |
| Full Native Regression | `pio test -d code_hardware -e native -v` | `0` | **203/203 PASS** (167 baseline + 36 Stage 10B di 12 suite) | [10b-rem-native.txt](evidence/10b-rem-native.txt) |
| Full ASan + UBSan | `bash code_hardware/scripts/verify_native_sanitizers.sh -v` | `0` | **203/203 PASS** (0 sanitizer/leak findings) | [10b-rem-sanitizer.txt](evidence/10b-rem-sanitizer.txt) |
| Targeted Mutation Testing | `python3 artifact/011-stage-10-sorting-fsm/evidence/check-10b-rem-mutations.py` | `0` | **37/37 non-equivalent mutations detected** (0 survivors; 18 baseline + 14 Pass 1 + 5 Pass 2) | [check-10b-rem-mutations.py](evidence/check-10b-rem-mutations.py) · [10b-rem-mutations.txt](evidence/10b-rem-mutations.txt) |
| ESP32 Builds (10 envs) | `pio run -d code_hardware -e esp32doit-devkit-v1 -e smoke_01_esp32 ... -e timing_10a` | `0` | **10/10 SUCCESS** (production disarmed, 8 smoke, `timing_10a`) | [10b-rem-build.txt](evidence/10b-rem-build.txt) |
| Integrity, Isolation, ELF & Checksums | Verifikasi manifest 101 file, 7 file dalam scope, `main.cpp == HEAD`, ESP32 `platformio.ini == 10A`, 4 arsip final, negative compile guards (`ARDUINO`/`ESP_PLATFORM`), public constructor isolation, ELF symbols (`esp32doit-devkit-v1` & `timing_10a`), preservasi historical Codex evidence | `0` | **ALL PASS**; 11 file evidence remediasi di-hash di `10b-rem-evidence.sha256` | [10b-rem-integrity.txt](evidence/10b-rem-integrity.txt) · [10b-rem-source.sha256](evidence/10b-rem-source.sha256) · [10b-rem-evidence.sha256](evidence/10b-rem-evidence.sha256) |

### Pemetaan Requirement Stage 10B (`R01–R08`)
- **`R01` (Timing & Option A):** Terverifikasi lokal (healthy 4/5 ms, held-color fault 8/10 ms, local stop ≤18 ms, publication <2.500 ms, ping ≥61.000 µs, `Overrun` langsung `abandon()`, satu basis `millis()`/`micros()`). Target ESP32 fisik tetap `OPEN`.
- **`R02` (Single owner Wire/HC-SR04/servo):** Terverifikasi lokal via `Integration.hpp` (nominal, NACK, stop Wire-restore, hardwareFault zero-Wire abandon + `color.begin()` recovery) dan isolasi ELF.
- **`R03` (Attempt/freshness & auth, isolasi disarmed):** Terverifikasi lokal termasuk `C3` (slow/faulted `isReady()` tidak tertutupi `Hold`), `ARDUINO`/`ESP_PLATFORM` `#error`, dan constructor public disarmed.
- **`R04` (Sequential interlock & clearance terpisah):** Terverifikasi lokal termasuk `C1`, `C2`, `gateClearanceMs` pada late Exit, Opsi 1 Aditif `closedAllowanceMs + downstreamClearanceMs` pada `WaitingClearance` & `Rehome::Guide` (dengan validasi anti-overflow & rollover), `S04a`, `S09`, `S11`, dan PWM ledger penuh pada semua state.
- **`R05` (Fault containment & explicit recovery):** Terverifikasi lokal (`holdCommand()` tanpa unconditional detach, `F05` lost route + `unexpectedEmpty` → `Fault`, `GateState::Fault` recovery → `Fault`, `I2` open-gate recovery reset `stateSinceMs_`, `I3` hold guard pada `Fault` drain).
- **`R06` (Cycle identity & exactly-once `CycleOutcome`):** Terverifikasi lokal termasuk `I4` (`guideCommandDeg` tetap tercatat saat deadline fault di `PositioningGuide`), `begin()` pending-`outcome_` backpressure, validasi penuh 28 outcome random trace dan 36 timed sequences.
- **`R07` (Oracle, regression, sanitizer, mutation):** 203/203 native, 203/203 ASan/UBSan, 37/37 mutasi non-ekuivalen terdeteksi.
- **`R08` (Honest empirical separation):** Seluruh nilai `SortingPolicy`, endpoint, settling, dan clearance berstatus `PROVISIONAL / CALIBRATION_REQUIRED`; `commanded-closed` dibedakan tegas dari `physical closed`; `B01–B06`, Wokwi runtime, dan bench tetap `NOT RUN / PENDING`.

---

## 4. Remaining Blockers & Risiko Residual

- **Production timing gate `OPEN`:** Membutuhkan pengukuran `timing_10a` pada ESP32 fisik dengan instrumen bench.
- **Stage 5B & Stage 8B:** Kalibrasi optik/EC-01/endpoint fisik dan ekspor model Random Forest aktual + 100% golden-vector parity tetap prasyarat penerimaan penuh.
- **Stage 10C (`B01–B06`), Wokwi runtime, dan Stage 17–18:** Tetap `PENDING / NOT RUN`; firmware produksi tetap `DISARMED` di `main.cpp`.
- **Catatan pre-existing di luar scope:** `code_hardware/include/hardware/ColorSensor.hpp:78` memiliki trailing whitespace pre-existing (sengaja tidak disentuh agar scope remediasi tetap bersih pada 7 file Stage 10B).

---

## 5. Handoff & Rekomendasi

- **Rekomendasi Acceptance Stage 10B:** **READY FOR LOCAL ACCEPTANCE.** Seluruh temuan Critical dan Important dari dua putaran review independen telah diremediasi dengan TDD RED→GREEN dan seluruh gate lokal (203/203 native & ASan/UBSan, 37/37 mutasi, 10/10 build ESP32, isolasi disarmed) lulus 100%.
- **Satu langkah berikutnya (menunggu persetujuan Doni):**
  - Jika Doni memberikan **`ACCEPT STAGE 10B LOCAL`**, langkah berikutnya adalah mengarsipkan snapshot diterima ke `artifact/011-stage-10-sorting-fsm/10b/final/` sesuai `STD-ARTIFACT-01`, kemudian merencanakan **Stage 11 — Per-Fruit Event Logging** berbasis kontrak `CycleOutcome`.
- **Status saat ini:** Berhenti sesuai batasan; `10b/final/` belum dibuat dan Stage 11 belum dimulai.
