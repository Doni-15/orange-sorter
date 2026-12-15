# Stage 10B — Independent Review & Targeted Remediation Plan

**Waktu:** `2026-12-13T15:25:25+07:00` (WIB)  
**Agent / Runtime:** Antigravity CLI (`agy`) · Main Agent + Native Read-Only Subagent (`research`, conversation `1490c8e9-ec91-43f2-b57c-929d12d79915`)  
**Stage & Jenis Pekerjaan:** Stage 10B — Independent Code Review, Evidence Reconciliation & Targeted Remediation Plan  
**Status:** `AWAITING_APPROVAL` (Review selesai; ditemukan 3 Critical & 5 Important defects; Stage 10B **belum direkomendasikan** untuk local acceptance sebelum remediasi terarah). Stage 10 keseluruhan `PARTIAL`, production timing gate `OPEN`, firmware produksi `DISARMED`, Stage 10C `PENDING`.

---

## 1. Baseline & Evidence Reconciliation

- **Repository:** `Doni-15/orange-sorter`, branch `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`.
- **Working tree awal & akhir:** Seluruh source, test, konfigurasi, dan arsip historis Stage 0–10A dipertahankan utuh (nol edit pada `code_hardware/`, `simulasi_opengl/`, `PROJECT_BASELINE.md`, atau arsip `final/`).
- **Rekonsiliasi Source Hash & Arsip (fresh read-only checks):**
  - `sha256sum -c artifact/011-stage-10-sorting-fsm/evidence/10b-source.sha256` → **101/101 OK (`EXIT=0`)**. Audit direktori mengonfirmasi tepat 101 file pada `code_hardware/{include,src,test}` + `platformio.ini`, tanpa file ekstra atau hilang.
  - `(cd artifact/011-stage-10-sorting-fsm/10a/final && sha256sum -c SHA256SUMS)` → **PASS (`EXIT=0`)**.
  - `(cd artifact/011-stage-10-sorting-fsm/timing-decision/final && sha256sum -c SHA256SUMS)` → **PASS (`EXIT=0`)**.
  - `(cd artifact/011-stage-10-sorting-fsm/recovery/final && sha256sum -c SHA256SUMS)` → **PASS (`EXIT=0`)**.
- **Audit Log Evidence Codex (historis, cocok dengan hash revisi saat ini — tidak dijalankan ulang sia-sia saat review):**
  - [10b-native.txt](evidence/10b-native.txt): 12 suite, **187/187 PASS** (`test_sorting_fsm`: 20 test; 46.810 exhaustive traces, 32×1.000 randomized seed `0xEC010010`, 500 sukses + 500 stopped/recovered, 29 edges, 39 transition pairs).
  - [10b-sanitizer.txt](evidence/10b-sanitizer.txt): ASan/UBSan **187/187 PASS**.
  - [10b-mutations.txt](evidence/10b-mutations.txt): **18/18 non-equivalent mutations detected** pada subset control 18 test.
  - [10b-build.txt](evidence/10b-build.txt): **10/10 ESP32 builds SUCCESS** (`esp32doit-devkit-v1`, `smoke_01`..`08`, `timing_10a`).
  - [10b-integrity.txt](evidence/10b-integrity.txt): Dependency lock cocok HEAD, `main.cpp` unchanged, negative compile guards (`ARDUINO`/`ESP_PLATFORM`) PASS, ELF disarmed isolation PASS.
- **Kesimpulan Evidence:** Evidence Codex sah terhadap revisi source saat ini, tetapi independent review membuktikan keberadaan defect fungsional/keselamatan konkret (C1–C3, I1–I4) dan blind spot oracle/mutasi (I5) yang lolos dari 187 test dan 18 mutasi tersebut.

---

## 2. Skills & Subagent Verification

| Komponen | Lokasi / Tipe | Status Eksekusi | Tujuan |
|---|---|---|---|
| `using-superpowers` | `.agents/skills/using-superpowers/SKILL.md` + `superpowers-main/.../antigravity-tools.md` | Native AGY | Bootstrap skill & pemetaan tool AGY |
| `requesting-code-review` | `.agents/skills/requesting-code-review/SKILL.md` + `code-reviewer.md` | Native AGY | Protokol independent review melalui subagent bersih |
| `receiving-code-review` | `.agents/skills/receiving-code-review/SKILL.md` | Native AGY | Verifikasi teknis baris-per-baris terhadap setiap temuan reviewer |
| `systematic-debugging` | `.agents/skills/systematic-debugging/SKILL.md` | Native AGY | Root-cause analysis (Phase 1–2) untuk defect C1–C3 & I1–I4 |
| `test-driven-development` | `.agents/skills/test-driven-development/SKILL.md` | Native AGY | Struktur RED–GREEN untuk rencana remediasi |
| `writing-plans` | `.agents/skills/writing-plans/SKILL.md` | Native AGY | Penyusunan rencana remediasi terarah |
| `verification-before-completion` | `.agents/skills/verification-before-completion/SKILL.md` | Native AGY | Disiplin bukti sebelum klaim/status |
| Custom agent `orange-sorter` | `.agents/agents/orange-sorter.md` | Terverifikasi (`mainAgent: true`, `subagent: false`) | Profil main agent, bukan subagent reviewer |
| Native subagent `research` | `invoke_subagent(TypeName="research")` (`1490c8e9-ec91-43f2-b57c-929d12d79915`) | Aktif & selesai (read-only) | Independent code review Stage 10B tanpa riwayat sesi induk; `swarm` tidak digunakan |

---

## 3. Hasil Independent Review (Terverifikasi terhadap Source Aktual)

### Ringkasan 11 Area Audit

| # | Area Audit | Status | Ringkasan |
|---:|---|---|---|
| 1 | S1/S2 interlock | **ISSUE** | Tidak ada gerak simultan S1+S2, tetapi kehilangan interlock di `FruitDetected` (`C1`) atau interupsi saat `rehome()` aktif (`C2`) masuk `Hold` alih-alih `Fault`. |
| 2 | Acquisition & classification admission | **ISSUE** | Admission `Measuring` dan `ClassificationAdmission` kuat; `Classifying` Tick 2 (`C3`) menutupi overrun/fault saat `!decisionReady()` sebagai `Hold / Classification`. |
| 3 | Cycle identity | **PASS** | Binding `cycleId`/`attemptId`, non-zero check, rollover `UINT32_MAX -> 1`, anti-replay lintas `begin()` solid. |
| 4 | Permission validation | **ISSUE** | Guard sinkron kuat, tetapi terdampak `C2`, `C3`, dan `I3` (`Fault` drain tidak memeriksa `measurementHold().allowsWire()`). |
| 5 | Deadline & timing | **ISSUE** | Komparator eksklusif/inklusif dan rollover tepat; `tick(now)` mencampur `now` dan `millis()` (`I1`), `Rehome::Gate -> GateClosing` tidak me-reset `stateSinceMs_` (`I2`), dan `C3` melewatkan `timing_.finish()`. |
| 6 | Stop & recovery | **ISSUE** | `holdCommand()` menahan PWM tanpa detach; terdampak `C2`, `I2`, `I3`, dan `I5` (`begin()` backpressure `outcome_` belum teruji). |
| 7 | Gate & downstream clearance | **ISSUE** | Variabel terpisah ada di source, tetapi `gateClearanceMs` 100% tidak teruji dan `closedAllowanceMs` tertutup `max` vs `+` serta belum teruji (`I5`). |
| 8 | Release marker | **PASS** | Urutan `authorizeExit()` → `commandOpen()`, rollback via `tracker.reset()`, dan single post-marker Exit solid (gap test `S04` dicatat di `I5`). |
| 9 | Exactly-once `CycleOutcome` | **ISSUE** | Slot tunggal, immutability, dan nol outcome untuk non-admitted cycle solid; `guideCommandDeg` hilang saat fault di `PositioningGuide` (`I4`) dan `begin()` `outcome_` guard belum teruji (`I5`). |
| 10 | Production disarmed isolation | **PASS** | Guard `#error` untuk `ARDUINO`/`ESP_PLATFORM`, constructor public disarmed, `main.cpp` & ESP32 `platformio.ini` utuh, ELF disarmed terverifikasi. |
| 11 | Test quality & oracle honesty | **ISSUE** | Blind spot mutasi non-ekuivalen (`gateClearanceMs`, `begin() outcome_`, `closedAllowanceMs`), oracle PWM `Fixture::step()` parsial, window 16 ms bounded-enum terlalu pendek untuk 61 ms presence, outcome random trace dibuang tanpa assert, serta gap skenario `S04`/`S09`/`S11`/real-`Fault`-drain (`I5`). |

### Defect Terkonfirmasi (Root Cause & Bukti Source)

#### Critical (Must Fix)

1. **`C1` — `FruitDetected` memetakan kehilangan interlock S1/S2 atau gagal drain sensor ke `Hold / Presence`**
   - **Source:** `code_hardware/src/application/OrangeSorter.cpp:443-446`
   - **Akar masalah:** Satu `if (!gateClosed() || !guideAt(kStandby) || !fruitLive(now) || !p.drainPresence(p.context))` langsung memanggil `finish(CycleDisposition::Rejected, CycleReason::Presence, now)`. Bila route S1/S2 hilang sementara `drainPresence()` sukses, `OrangeSorter` berakhir di `SystemState::Hold` padahal S1 tidak tervalidasi closed (melanggar `002-fsm-and-safety.md:46` dan bertentangan dengan `Idle:438`, `Measuring:463`, `Classifying:511`). Bila `drainPresence()` gagal pada baris 443 lalu sukses pada panggilan ulang di `finish():214`, kegagalan drain sensor berubah menjadi `Hold / Presence`.
2. **`C2` — Interupsi pada `rehome()` aktif atau ketika S1/S2 berada di posisi non-safe masuk `Hold` alih-alih `Fault`**
   - **Source:** `code_hardware/src/application/OrangeSorter.cpp:237-240`, `256-259`, `350-352`
   - **Akar masalah:** Setelah S1 mulai menutup (`Rehome::GateClosing` saat recovery dari S1 terbuka/Held) atau S2 bergerak (`Rehome::Guide` / `Rehome::GuideReturning`), pencabutan izin (`238`), `!classifierReady` atau expiry `emptyLive(now)` sesudah `isReady()` (`257`), maupun `Arrival` dengan `arrivalCount == 1` (`351`) memanggil `finish(CycleDisposition::Rejected, ...)` → `SystemState::Hold` meski S1 masih `GateState::Held` (terbuka parsial) atau S2 sedang slew. Baris `246-248` sendiri sudah mensyaratkan `Fault` saat `rehome_ != Rehome::Gate`.
   - **Aturan perbaikan:** `Hold` pada `Uninitialized` hanya sah jika `rehome_ == Rehome::Gate` **dan** tidak ada aktuator yang ter-attach di posisi tidak aman (`(!gate.isReady() || gateClosed()) && (!guide.isReady() || guideAt(kStandby))`); selain itu wajib `Fault`.
3. **`C3` — `Classifying` Tick 2 (`!decisionReady()`) menutupi timing overrun, `stop`, `hardwareFault`, dan deadline sebagai `Hold / Classification`**
   - **Source:** `code_hardware/src/application/OrangeSorter.cpp:515-517` (dan `530-531`, `537-538`, `557-558`)
   - **Akar masalah:** `decisionReady()` memanggil `io_->classifier.isReady()`. Jika `isReady()` melampaui 4.000 µs atau memicu `stop`/`hardwareFault`/`motionTimeoutMs` lalu mengembalikan `false`, baris `516` memanggil `finish(Rejected, Classification, now)` (`running_ = false`), sehingga `tick():699` langsung `return;` dan melewatkan pemeriksaan `timing_.finish()`/`after` di baris `703-710`. Hal serupa pada `PositioningGuide:530`, `GuideSettling:537`, dan `ReleasingFruit:557` mencatat `CycleReason::Interlock` dengan `now` basi alih-alih `Timing`/`Stop`/`Actuator`/`Timeout` dengan `millis()` segar.

#### Important (Should Fix)

4. **`I1` — `tick(uint32_t now)` mencampur parameter `now` dengan `millis()`** (`OrangeSorter.cpp:646, 658`, serta stale `now` di `277, 308, 542`). Jika caller mengoper `now` yang tertinggal 1 ms dari `millis()` saat `Fault` drain, `now - stateSinceMs_` underflow menjadi `~4,29e9 >= kDrainWindowMs`, memicu `abandon()` prematur; jika `now` stagnan, drain tidak pernah berakhir.
5. **`I2` — `Rehome::Gate -> Rehome::GateClosing` tidak me-reset `stateSinceMs_`** (`OrangeSorter.cpp:280`, bandingkan `292` dan `311`). Recovery dari S1 terbuka penuh (`90° → 0°`, ~724 ms pada 4 ms tick) setelah beberapa ping tunggu `Empty` dapat terkena spurious `Fault / Timeout` pada policy valid seperti `motionTimeoutMs = 750..1000`.
6. **`I3` — `Fault`-state cleanup tidak memeriksa `measurementHold().allowsWire()` sebelum memanggil `p.poll()`** (`OrangeSorter.cpp:645-651`). Koordinator wajib langsung memanggil `p.abandon()` bila `!measurementHold().allowsWire()` (mis. `hardwareFault` atau hilangnya hold S1/S2), tidak hanya mengandalkan defensive check di `CooperativeAcquisition`.
7. **`I4` — `CycleOutcome::guideCommandDeg` hilang saat fault di `PositioningGuide`** (`OrangeSorter.cpp:390-400`). Asimetris dengan `advanceGate():414-415`: bila step PWM S2 terjadi lalu `checkMotionWindow()` gagal pada deadline/stop, `guideCommandDeg` tetap `std::nullopt`.
8. **`I5` — Blind spot test & oracle yang meloloskan mutasi keselamatan non-ekuivalen:**
   - `policy.gateClearanceMs` (`OrangeSorter.cpp:570`) 100% tidak teruji.
   - `outcome_` backpressure pada `OrangeSorter::begin()` (`OrangeSorter.cpp:70`) 100% tidak teruji.
   - `policy.closedAllowanceMs` (`OrangeSorter.cpp:298, 596`) belum teruji; di `WaitingClearance:596-597` perilaku `max` vs `+` perlu dikonfirmasi Doni (lihat §4).
   - `Fixture::step()` (`Fixture.hpp:199-220`) tidak memeriksa tulis PWM gate di luar `ReleasingFruit` maupun izin/interlock penuh pada `ClosingGate` & `kGuidePin`.
   - `Sequences.hpp`: 46.810 trace berdurasi ≤16 ms (di bawah 61 ms idle presence), dan `Sequences.hpp:73` membuang hasil `takeOutcome()` tanpa assertion.
   - Gap skenario matriks: `S04` (`commandOpen()` gagal sesudah `authorizeExit()`), `S09` (fault/arrival di `ClosingGate`), `S11` (S2 fault/route-loss di `ReturningGuide`), integrasi `Fault`-state drain & `abandon()` dengan `CooperativeAcquisition` nyata, dan batas ±1 ms/µs.

#### Minor (Dicatat — opsional/ringan saat remediasi)
- `M1`: Tambah fail-fast `else if (!io_->gate.isMoving())` pada `advanceGate()` (`420-426`) agar simetris dengan `advanceGuide()`.
- `M2`: Seragamkan urutan prioritas `CycleReason` (`Actuator > Stop > Timeout > Timing > Interlock`) lewat helper kecil.
- `M3`: Hapus parameter `uint32_t` tak terpakai pada private helper `OrangeSorter::decisionReady()`.
- `M4`: Perilaku ketat `!emptyLive(now)` pada `ReturningGuide:614` & `LoggingAndReset:621` dipertahankan (fail-closed, bukan defect).
- `M5`: Gunakan `!guideAt(kStandby)` di `Measuring:463` agar konsisten dengan `Idle`/`FruitDetected`/`Classifying`.

---

## 4. Keputusan Desain Terbuka untuk Konfirmasi Doni

Sebelum implementasi remediasi dimulai, mohon konfirmasi 1 detail semantik pada `WaitingClearance` (`OrangeSorter.cpp:596-597` vs `002-fsm-and-safety.md:25,42`):
- **Opsi 1 (Direkomendasikan — Aditif):** `reached(now, stateSinceMs_, policy.closedAllowanceMs + policy.downstreamClearanceMs)` dan `validPolicy()` memeriksa `p.closedAllowanceMs + p.downstreamClearanceMs < p.motionTimeoutMs` — simetris dengan `openAllowanceMs + holdMs` pada `WaitingSettle`.
- **Opsi 2 (Paralel — `max`):** Pertahankan `reached(closedAllowanceMs) && reached(downstreamClearanceMs)` jika keduanya dihitung paralel dari `S1 commanded closed`, lalu tambahkan uji eksplisit saat `closedAllowanceMs > downstreamClearanceMs` dan pada `Rehome::Guide`.

---

## 5. Rencana Remediasi Terarah (Scope, Non-Goals, Tasks, Rollback)

### Scope & File Terdampak
- **Diubah (hanya setelah persetujuan Doni):**
  - `code_hardware/src/application/OrangeSorter.cpp` (perbaikan `C1–C3`, `I1–I4`, plus `M1–M3, M5` ringan & keputusan `closedAllowanceMs`)
  - `code_hardware/include/application/OrangeSorter.hpp` (hanya hapus parameter tak terpakai pada private `decisionReady()`; **tidak mengubah public API**)
  - `code_hardware/test/native/test_sorting_fsm/{Fixture,Behavior,Sequences,Integration}.hpp`, `test_main.cpp`
  - `artifact/011-stage-10-sorting-fsm/evidence/check-10b-mutations.py` (tambah mutasi baru untuk `C1–C3`, `I3–I4`, `gateClearanceMs`, `begin() outcome_`, `closedAllowanceMs`)
- **Sengaja TIDAK diubah (Non-Goals):**
  - `code_hardware/src/main.cpp`, `code_hardware/platformio.ini`, seluruh `include/config/*`, driver Stage 1–5 (`src/hardware/*`, `src/calibration/*`), `CooperativeAcquisition`, `UltrasonicSampler`, `FruitPresenceTracker`, `MeasurementAcquisition`, `ClassificationAdmission`, `src/classification/*`, `simulasi_opengl/*`, BOM/GPIO/wiring, dependency locks, arsip `final/` sebelumnya.
  - Tidak ada Stage 11 logging, tidak ada arming/flashing/bench fisik, tidak ada commit/push/branch.

### Urutan Eksekusi (TDD RED → GREEN → Verify → Independent Review)
1. **Task 1 (C1, C2, I2):** Tulis failing tests di `Behavior.hpp` untuk `FruitDetected` lost interlock/drain -> `Fault`, active `rehome()` interruption (`GateClosing`/`Guide`/`GuideReturning` + `arrivalCount=1`) -> `Fault`, dan open-gate recovery tidak spurious-timeout. Verifikasi RED → implementasikan fix minimal di `OrangeSorter.cpp` → verifikasi GREEN.
2. **Task 2 (C3, I1, I3, I4, M1–M3, M5):** Tulis failing tests untuk slow/faulted `isReady()` pada `Classifying` Tick 2 & `PositioningGuide`/`GuideSettling`/`ReleasingFruit`, `tick(staleNow)` saat `Fault` drain/stop, `Fault` drain saat `!allowsWire()` langsung `abandon()`, dan `guideCommandDeg` tetap tercatat saat step PWM S2 terakhir kembali pada deadline. Verifikasi RED → implementasikan fix minimal di `OrangeSorter.cpp` (`OrangeSorter.hpp` untuk `M3`) → verifikasi GREEN.
3. **Task 3 (I5 — Oracle, Matrix & Mutation Hardening):** Tambah test `gateClearanceMs` (late Exit), `begin()` pending-outcome backpressure saat `Fault`/`Hold`, `closedAllowanceMs` (di `Rehome::Guide` & `WaitingClearance` sesuai opsi Doni), `S04` open-fail marker rollback, `S09` `ClosingGate` fault, `S11` `ReturningGuide` fault, `Integration.hpp` `stop` saat `Measuring` + `Fault`-drain/abandon/recovery dengan `CooperativeAcquisition` nyata, perluasan invariant PWM di `Fixture::step()`, assertion `takeOutcome()` di `Sequences.hpp`, dan mutasi baru di `check-10b-mutations.py`.
4. **Task 4 (Fresh Verification Gate & Fresh Independent Review):**
   - `pio test -d code_hardware -e native -v`
   - `bash code_hardware/scripts/verify_native_sanitizers.sh -v`
   - `python3 artifact/011-stage-10-sorting-fsm/evidence/check-10b-mutations.py`
   - `pio run -d code_hardware -e esp32doit-devkit-v1 -e smoke_01_esp32 -e smoke_02_i2c_scan -e smoke_03_tcs34725 -e smoke_04_hcsr04 -e smoke_05_oled -e smoke_06_servo_s1 -e smoke_07_servo_s2 -e smoke_08_integrated -e timing_10a`
   - Compile probes negatif (`ARDUINO`, `ESP_PLATFORM`), public constructor isolation, ELF disarmed symbol check, arsip checksums, refresh `10b-source.sha256` & evidence logs.
   - Jalankan fresh read-only independent review via native AGY `research` subagent.
   - Tulis laporan hasil di `artifact/011-stage-10-sorting-fsm/012-10b-remediation-and-review.md` dan berhenti untuk acceptance Doni.

### Rollback Aman
Perubahan remediasi hanya menyentuh `OrangeSorter.{hpp,cpp}`, `test_sorting_fsm/*`, dan `check-10b-mutations.py`. Backup snapshot hash sebelum edit akan disimpan di `artifact/011-stage-10-sorting-fsm/evidence/` tanpa menyentuh `git reset/checkout` destruktif terhadap perubahan lain pada working tree.

---

## 6. Acceptance Criteria, Blockers & Persiapan Stage 11

- **Acceptance Criteria Remediasi Stage 10B:**
  - Seluruh defect `C1–C3` dan `I1–I5` memiliki bukti RED→GREEN, nol regresi pada baseline 167 test + seluruh test Stage 10B, ASan/UBSan 100% PASS, 100% mutasi non-ekuivalen (18 lama + tambahan) terdeteksi, 10/10 ESP32 builds PASS, isolasi produksi disarmed PASS, dan fresh independent review memberikan verdict *Ready for local acceptance*.
- **Remaining Blockers (tidak ditutup oleh Stage 10B lokal):**
  - Production timing gate `OPEN` (butuh pengukuran fixture `timing_10a` pada ESP32 aktual).
  - Stage 5B physical calibration, Stage 8B actual RF model + golden-vector parity, Stage 10C bench B01–B06, Wokwi runtime, dan Stage 17–18 academic acceptance.
- **Rekomendasi Acceptance Stage 10B saat ini:** **HOLD / BELUM SIAP LOCAL ACCEPTANCE** hingga remediasi terarah `C1–C3` dan `I1–I5` selesai diverifikasi.
- **Persiapan Checkpoint Stage 11 (baru dimulai setelah Stage 10B `LOCAL ACCEPTED` & diarsipkan ke `10b/final/`):**
  - Kontrak `CycleOutcome` sudah menyediakan seluruh field inti (`cycleId`, `uptimeMs`, `disposition`, `reason`, `attemptId`, `measurement`, `labels`, `route`, `guideCommandDeg`, `openAccepted`, `commandedOpen`, `chamberExit`) untuk membentuk `SortingRecord` & CSV per-fruit pada Stage 11.
  - Perbaikan `I4` (`guideCommandDeg` tidak hilang saat fault di `PositioningGuide`) dan `C1–C3` memastikan Stage 11 tidak mencatat disposition/reason atau sudut servo yang menyesatkan.
  - Stage 11 harus tetap menjaga alokasi statis/zero-heap (`Logger.hpp`) dan memisahkan anggaran I/O Serial dari critical section FSM.

---

## 7. Handoff

- **Satu usulan langkah berikutnya:** Eksekusi rencana remediasi terarah Stage 10B ini (Tasks 1–4) setelah persetujuan Doni (`APPROVE STAGE 10B REMEDIATION` + pilihan `closedAllowanceMs` Opsi 1 atau Opsi 2).
- **Status approval:** `AWAITING_APPROVAL` — berhenti sebelum mengubah source.
- **File wajib dibaca agent penerus:** Dokumen ini, [010-10b-local-implementation.md](010-10b-local-implementation.md), [002-fsm-and-safety.md](002-fsm-and-safety.md), [003-verification-matrices.md](003-verification-matrices.md), `code_hardware/src/application/OrangeSorter.cpp`, dan `code_hardware/test/native/test_sorting_fsm/*`.
