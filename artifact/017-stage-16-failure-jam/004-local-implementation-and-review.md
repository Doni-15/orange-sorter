# Stage 16 — Failure & Jam Handling: Local Implementation, Remediation & Independent Review Report

## 1. Metadata & Status

- **Waktu selesai:** `2026-12-14T09:00:00+07:00` (WIB)
- **Agent / Runtime:** Antigravity CLI (`agy`) · Native inline execution + independent read-only `research` subagent (`3dc94392-e5c0-4678-9f28-cf019f552728`)
- **Stage & Jenis Pekerjaan:** Stage 16 — Failure & Jam Handling (klasifikasi 21 mode kegagalan dalam 5 kelas prioritas, deteksi dugaan jam berbatas berbasis BOM terkunci, kebijakan containment aktuator 15-state tanpa unconditional detach/auto-cycling, gerbang recovery 10-prasyarat anti-bypass remote `V4=1`, proyeksi diagnostik OLED/Blynk, deteksi pelanggaran ordering `displayView()`, serta inventaris gap Full Software Integration)
- **Status Lokal:** **`READY FOR LOCAL REVIEW`** *(menunggu acceptance eksplisit Doni sebelum arsip `artifact/017-stage-16-failure-jam/final/` dibuat)*
- **Status Stage 16 Keseluruhan:** `PARTIAL` *(Wokwi runtime `NOT RUN`; kalibrasi batas waktu jam & validasi fault/jam fisik ESP32 tetap `PENDING_PHYSICAL_VALIDATION` sesuai [`002-empirical-protocol.md`](002-empirical-protocol.md))*
- **Status Gate Proyek:** Production timing gate **`OPEN`** · Production firmware **`DISARMED`**

---

## 2. Baseline, Otorisasi & Skills

- **Repository:** `Doni-15/orange-sorter` · **Branch:** `master` · **HEAD:** `89e05c1a25a2f7be879b9d2321c39224c37d5be2`
- **Checkpoint Sebelum Stage 16:** Stage 0–15 (**14/14** arsip final ber-`SHA256SUMS` OK, termasuk **Stage 15** yang baru diarsipkan di [`016-stage-15-offline-queue/final/README.md`](../016-stage-15-offline-queue/final/README.md), 25 file, `SHA256SUMS` OK, 329/329 tautan relatif valid) seluruhnya **`LOCAL ACCEPTED AND ARCHIVED`**.
- **Otorisasi:** Otorisasi eksplisit Doni (`ACCEPT STAGE 15 LOCAL IMPLEMENTATION AND VERIFICATION.` & `APPROVE STAGE 16 — FAILURE & JAM HANDLING.`) berbasis `STD-DEV-01`, `STD-CAL-01`, `STD-DEPLOY-01`, `STD-TEST-01`–`08`, `STD-ARTIFACT-01`.
- **Skills digunakan:** `using-superpowers`, `writing-plans`, `test-driven-development`, `systematic-debugging`, `requesting-code-review`, `receiving-code-review`, `verification-before-completion`.

---

## 3. Arsitektur Keselamatan, Klasifikasi Kegagalan, Dugaan Jam & Recovery

1. **Preservasi Arsitektur Tunggal Stage 10A–15 (§3):**
   - `OrangeSorter` (Stage 10B) tetap menjadi **satu-satunya** pemilik FSM sortir (15 state) dan **satu-satunya** pemilik perintah aktuator S1/S2.
   - `SortingOutcomePipeline` (Stage 12) tetap menjadi **satu-satunya** konsumen `OrangeSorter::takeOutcome()` (`FaultSupervisor` melakukan **0** panggilan `takeOutcome()` dan **0** panggilan `detach()`).
   - Seluruh **135/135** file source/test/script pre-Stage-16 non-`platformio.ini` (termasuk `OrangeSorter.{hpp,cpp}`, `CooperativeAcquisition.{hpp,cpp}`, `SortingOutcomePipeline.{hpp,cpp}`, `CloudClient.{hpp,cpp}`, `OfflineRecordQueue.{hpp,cpp}`, `main.cpp`) tidak diubah sama sekali.
2. **Klasifikasi Kegagalan 21 Mode / 5 Kelas Prioritas (§4):**
   - Urutan prioritas deterministik: `SafetyFault > SuspectedObstruction > InvalidFruitOrMeasurement > RecoverableOperational > CommunicationFailure > None` (detail lengkap pada [`001-plan.md`](001-plan.md) §3).
   - `CommunicationFailure` (WiFi drop, NTP unavailable, Blynk auth/timeout, Serial backpressure, dan `OfflineRecordQueue` overflow `>64`) **tidak pernah** menghentikan sorting lokal atau menimpa/menghapus fault keselamatan yang sedang latched.
   - Kegagalan otonom `OrangeSorter` masuk `SystemState::Fault` (termasuk saat rehome `cycleId == 0` tanpa `CycleOutcome` atau saat `outcome_` tertahan Serial backpressure) langsung di-latch fail-closed di `observeTick()`, dan disempurnakan tanpa double-count ketika `CycleOutcome` masuk via `observeOutcomeRecord()`.
3. **Deteksi Dugaan Jam Berbatas & Jujur terhadap BOM Terkunci (§5):**
   - 5 mode dugaan jam calibration-ready (`JamDetectionPolicy`, provisional `STD-CAL-01`, rollover- & regression-safe): `MissingConfirmedExit` (hanya mulai saat `GateState::Open` dan berhenti begitu `emptyLive` teramati), `PersistentChamberOccupancy`, `GateClosureObstruction`, `MotionDeadlineStagnation` (hanya menghitung saat `gateMoving || guideMoving` aktif), dan `PostExitClearanceObstruction`.
   - `consecutiveBadEchoCount` dihitung ketat per ultrasonic ping berbeda (`presencePingId` / `presenceSampleUpdated`), bukan per tick 4 ms, sehingga 1 echo buruk sesaat tidak pernah memicu false fault dalam 20 ms.
   - `BomObservabilityLimits` menyatakan secara eksplisit dan jujur bahwa firmware tidak dapat mengukur posisi poros servo, torsi, arus stall, konfirmasi jatuh fisik ke wadah W1/W2/W3 (`physicalBinArrivalConfirmed == false`), maupun obstruksi hilir di luar FOV HC-SR04; `automaticClearCyclingAllowed == false` (nol automatic repeated servo cycling).
4. **Containment Spesifik per-State — Bukan Universal Unconditional Detach (§6):**
   - `evaluateStateContainment()` memetakan seluruh 15 `SystemState` × 7 `GateState` (`Detached, Closed, Opening, Open, Closing, Fault, Held`) + enum out-of-range (`16.800` kasus exhaustive terverifikasi oleh independent invariant oracle).
   - Tidak pernah mengembalikan `HoldClosedCommand` untuk `GateState::Open`, `Opening`, `Closing`, atau `Held` (mencegah penjepitan buah saat mid-travel), mengunci S2 (`HoldTarget_InterlockLocked`) setiap kali S1 tidak terkonfirmasi `Closed`, melarang Wire cleanup setiap kali `!holdAllowsWire`, `gateState != Closed`, route hilang, atau kode hardware/bus/sensor/actuator/timing/interlock fault aktif, serta menyatakan `softwareStopIsNotHardwareEstop = true` dan `powerLossSafetyNotGuaranteedByFirmware = true`.
5. **Recovery 10-Prasyarat, Anti-Bypass Remote `V4=1` & Reset Disarmed (§7):**
   - `evaluateRecovery()` / `attemptRecovery()` memvalidasi seluruh 10 prasyarat secara independen (`faultConditionCleared` + state non-running `Uninitialized/Hold/Fault`, `sensorsReady`, `actuatorsReady` termasuk `guideReady`/attached `gateReady`/`!moving`/`!guideFaultActive`, `calibrationReady`, `modelReady`, `clearanceConfirmed` termasuk `emptyLive`, `localOperatorAuthorized`, `timingValid` termasuk `productionArmed -> productionTimingGateClosed`, `noPendingOutcome`, `noStaleCycle`).
   - Remote `V4=1` tidak pernah dapat menghapus fault, melewati kesiapan, atau meng-arming sistem (`remoteRecoveryBypassBlockedCount`).
   - Otorisasi rehome bersifat single-shot (`rehomeAuthorizedForNextBegin -> rehomeInProgress_` hanya selama satu fase `Uninitialized`, dicabut otomatis begitu meninggalkan `Uninitialized` atau saat fault/stop/disarm).
   - `reset()` dan `resetSession()` selalu kembali **`DISARMED`** dan membersihkan konteks siklus/pengukuran lama.
6. **Konsistensi Diagnostik & Deteksi Ordering Invariant `displayView()` (§8 & §13):**
   - `observeOutcomeRecord()` menerapkan proteksi duplikat/stale rollover-safe dan menolak `Rejected` korup yang membawa flag open/exit; melacak `faultAfterExitCount` tanpa mengubah `SortingCounters` dan tanpa klaim `physicalBinArrivalConfirmed`.
   - `observePipeline()` mendeteksi setiap lompatan `snapshotVersion > 1` (`missedPipelineSnapshotCount`, `pipelineOrderingViolationDetected`) dan aman melintasi wraparound `UINT32_MAX -> 0u` lewat `!view.lastEvent.has_value()`.
   - Proyeksi OLED 21-kolom dijaga penuh oleh guard Option A `SortingOutcomePipeline::canFlushFullDisplay(state, sensorBusIdle)` (hanya `Hold`/`Fault` dengan `sensorBusIdle == true`).

---

## 4. Audit Resource, RAM & Stack Xtensa ESP32 (§9)

Seluruh angka diukur langsung dengan `xtensa-esp32-elf-g++` (`-fstack-usage` & `-S`, parser line-by-line deterministik O(N) dengan Python `-u` & timeout eksplisit) serta `xtensa-esp32-elf-{nm,size}` memakai metadata & flags `[env:esp32doit-devkit-v1]` ([`evidence/16-integrity.txt`](evidence/16-integrity.txt)):

| Metrik Resource (Target Xtensa ESP32) | Nilai Terukur | Catatan |
|---|---:|---|
| **`sizeof(application::FaultSupervisor)`** | **`248 B`** | Zero heap, zero C++ exceptions |
| `sizeof(application::FaultDiagnosticSnapshot)` | `120 B` | Snapshot diagnostik read-only |
| `sizeof(application::FaultObservationInput)` | `68 B` | Input per-tick const reference |
| `sizeof(application::RecoveryRequestInput)` | `72 B` | Input gerbang recovery const reference |
| `sizeof(application::StateContainmentPlan)` | `12 B` | Rencana containment 15-state |
| `sizeof(SortingOutcomePipeline)` (Stage 11–12) | `872 B` | Logger `628 B` + Counters `72 B` + state |
| `sizeof(NetworkTimeService)` (Stage 13) | `560 B` | WiFi/NTP state + owned buffers |
| `sizeof(CloudClient)` (Stage 14) | `2,776 B` | Blynk client + batch + owned buffers |
| `sizeof(OfflineRecordQueue)` (Stage 15) | `13,568 B` | 64 slot RAM FIFO (`13,312 B` + `256 B`) |
| **Combined Static Resource Stage 11–16** | **`18,024 B`** | **`17.60 KiB`** (`5.5%` dari `320 KiB` DRAM ESP32) |
| **`FaultSupervisor.cpp.o` `.text` / `.data` / `.bss`** | `10,240 / 0 / 0 B` | `defined_T = 20`, **7/7** `.o` Stage 11–16 zero-heap/zero-exception |
| **Max Xtensa Stack Frame (`FaultSupervisor`)** | **`224 B`** (static) | `observePipeline()` (`observeTick` = `160 B`, `reset` = `160 B`, `evaluateRecovery` = `80 B`, 0 dynamic stack) |
| **Peak Call-Chain Stack (`observePipeline` → `observeOutcomeRecord` → `validateEventRecord`)** | **`~368 B`** | `224 + 48 + ~96 B` (`4.5%` dari `8 KiB` Arduino `loopTask`) |
| **Worst-case `observeTick` / `evaluateRecovery` complexity** | **O(1)** | Nol loop atas riwayat, nol blocking wait, Option A `<= 4,000 us` (nol klaim fault allowance `8,000 us`) |

---

## 5. Inventaris File Terdampak & Sengaja Tidak Diubah

### File Diubah / Baru (7 file: 6 baru, 1 modifikasi 1 token)
| Path | Jenis | Alasan |
|---|---|---|
| `code_hardware/include/application/FaultSupervisor.hpp` | Baru | Kontrak publik Stage 16 (5 kelas, 21 mode, 5 jam inference, containment 15-state, recovery 10-prasyarat, proyeksi OLED/Blynk, deteksi ordering snapshot). |
| `code_hardware/src/application/FaultSupervisor.cpp` | Baru | Implementasi zero-heap, zero-exception, O(1) berbatas ketat beserta seluruh remediasi Pass 1 (`5C + 8I + 3M`). |
| `code_hardware/test/native/test_fault_handling/Oracle.hpp` | Baru | Independent non-tautological safety invariant oracle (BOM limits, anti-pinch, interlock, Option A Wire cleanup, recovery mask). |
| `code_hardware/test/native/test_fault_handling/Behavior.hpp` | Baru | 21 tes perilaku/exhaustive/oracle termasuk 21 mode kegagalan, `16.800` kasus containment (`15 state × 7 GateState`), `1.024` kombinasi recovery (`2^10`), `4.000`-step randomized safety oracle (`seed 0xEC010016`), rollover/regression, prioritas simultan, dan 6 tes regresi Pass 1. |
| `code_hardware/test/native/test_fault_handling/Integration.hpp` | Baru | 7 tes integrasi penuh Stage 10A–16 (injeksi fault di seluruh 8 fase aktif + recovery, jam missing exit & gate closure obstruction, `CooperativeAcquisition` hold loss / 0 Wire, queue penuh 64/64 + Serial backpressure + fault + reconnect, mixed cycles + deteksi pelanggaran ordering `displayView()`, FSM `releaseTimeoutMs` correlation + proteksi pending `CycleOutcome`, serta single-shot rehome tanpa override + uji 4 ms single bad echo). |
| `code_hardware/test/native/test_fault_handling/test_main.cpp` | Baru | Unity runner 28 tes Stage 16. |
| `code_hardware/platformio.ini` | Modifikasi (baris 95) | Menambahkan `+<application/FaultSupervisor.cpp>` hanya pada `[env:native]` `build_src_filter`. Baris `1–90` (seluruh target ESP32 & dependency) identik byte-per-byte dengan `artifact/016-stage-15-offline-queue/final/source/platformio.ini`. |

### File Sengaja Tidak Diubah
Seluruh **135/135** file source/test/script pre-Stage-16 non-`platformio.ini`, seluruh **14/14** arsip final ber-`SHA256SUMS`, BOM 19/19, GPIO/wiring, `simulasi_opengl/`, dependency terkunci, dan `Secrets.hpp` (tidak ada/tidak ter-track). *(Catatan: file untracked `watch_20261214-082912` dan `watch_20261214-082913` di root workspace bukan bagian Stage 16 dan tidak diubah/disertakan.)*

---

## 6. Matriks Verifikasi Aktual & Pemisahan Jenis Bukti

| Jenis Bukti | Command Aktual | Exit | Hasil Terverifikasi | File Bukti |
|---|---|---:|---|---|
| **TDD RED Awal** (Native) | `pio test -d code_hardware -e native -f native/test_fault_handling -v` (stub awal) | `1` | **20/20** behavioral FAIL (0 compile error/warning) | [`evidence/16-tdd-red.txt`](evidence/16-tdd-red.txt) |
| **TDD RED Remediasi Pass 1** (Native) | `pio test -d code_hardware -e native -f native/test_fault_handling -v` (sebelum fix Pass 1) | `1` | **7/7** tes regresi Pass 1 FAIL secara behavioral (`C-01`–`C-05`, `I-01`–`I-06`, `M-01`–`M-02`), 0 warning/error | [`evidence/16-review-red.txt`](evidence/16-review-red.txt) |
| **Stage 16 TDD GREEN** (Native) | `pio test -d code_hardware -e native -f native/test_fault_handling -v` | `0` | **28/28 PASS** (`16.800` exhaustive containment, `1.024` exhaustive recovery, `4.000`-step randomized safety oracle, `7` integrasi Stage 10A–16), 0 warning | [`evidence/16-tdd-green.txt`](evidence/16-tdd-green.txt) |
| **Full Native Regression** | `pio test -d code_hardware -e native -v` | `0` | **319/319 PASS** lintas 18 suite (291 baseline + 28 Stage 16), 0 warning | [`evidence/16-native.txt`](evidence/16-native.txt) |
| **ASan + UBSan + `-Werror -Wshadow`** | `bash code_hardware/scripts/verify_native_sanitizers.sh -v` | `0` | **319/319 PASS**, 0 leak, 0 UB | [`evidence/16-sanitizer.txt`](evidence/16-sanitizer.txt) |
| **Targeted Mutation Testing** | `timeout 180 python3 -u -B artifact/017-stage-16-failure-jam/evidence/check-16-mutations.py` | `0` | **54/54 DETECTED** (**0 survivors**, **0 errors**; 47 mutasi `FaultSupervisor.cpp` + 7 mutasi lintas batas `OrangeSorter.cpp`, `SortingCounters.cpp`, `CloudClient.cpp`) | [`evidence/16-mutations.txt`](evidence/16-mutations.txt) |
| **ESP32 Target Compilation (10/10)** | `pio run -d code_hardware -e <env>` (`esp32doit-devkit-v1`, `smoke_01`–`08`, `timing_10a`) | `0` | **10/10 SUCCESS**, 0 project warnings, **7/7** objek `.o` Stage 11–16 terkompilasi | [`evidence/16-build.txt`](evidence/16-build.txt) |
| **Xtensa Resource, Stack, ELF & Archives** | `timeout 120 python3 -u -B .../run_stage16_integrity.py` (`xtensa-esp32-elf-{g++,nm,size}` + O(N) parser) | `0` | `ZERO_HEAP_BLOCKING_DETACH_AND_NO_TAKE_OUTCOME_SOURCE_OK`, `NO_SECRETS_TRACKED_OR_PRESENT_OK`, `ZERO_HEAP_AND_ZERO_EXCEPTIONS_OBJ_OK (7/7)`, `DISARMED_ELF_ISOLATION_OK`, `MAX_XTENSA_STACK_FRAME_BYTES=224`, `XTENSA_SIZEOF_ALL_OK (10/10)`, `ESP32_SECTIONS_EQUAL_15_FINAL=True`, `PRE_STAGE16_SOURCES_UNMODIFIED_OK (135/135)`, `ALL_PRIOR_ARCHIVES_OK (14/14)` | [`evidence/16-integrity.txt`](evidence/16-integrity.txt) |
| **Manifest SHA-256** | `sha256sum -c --quiet` | `0` | `16-source.sha256` **142/142 OK** · `16-evidence.sha256` **11/11 OK** (basename-relative) | [`evidence/16-source.sha256`](evidence/16-source.sha256) · [`evidence/16-evidence.sha256`](evidence/16-evidence.sha256) |
| **Wokwi Runtime** | — | — | **`NOT RUN`** | — |
| **Physical ESP32 Fault/Jam Bench** | — | — | **`PENDING_PHYSICAL_VALIDATION`** (`E16-01`–`E16-06`) | [`002-empirical-protocol.md`](002-empirical-protocol.md) |

---

## 7. Hasil Independent Read-Only Code Review (Subagent `3dc94392-e5c0-4678-9f28-cf019f552728`)

- **Pass 1 (`NEEDS REMEDIATION`):** Menemukan **5 Critical** (`C-01` autonomous `SystemState::Fault`/invalid enum tidak di-latch; `C-02` `consecutiveBadEchoCount` dihitung per 4 ms tick bukan per ping; `C-03` `GateState::Held`/`Closing`/`Open` fall-through ke `HoldClosedCommand`; `C-04` `observeOutcomeRecord` tanpa deduplikasi/stale guard & validasi `Rejected` ber-open/exit; `C-05` `evaluateRecovery` mengabaikan `guideReady`, attached `gateReady`, `moving`, dan active `sorterState`), **8 Important** (`I-01`–`I-08`), dan **3 Minor** (`M-01`–`M-03`).
- **Remediasi TDD RED→GREEN:** Seluruh **16/16** temuan Pass 1 direproduksi lewat [`evidence/16-review-red.txt`](evidence/16-review-red.txt) (`7/7` FAIL behavioral), diperbaiki terfokus pada boundary Stage 16, dan diverifikasi ulang lewat **28/28** Stage 16 GREEN, **319/319** full native & ASan/UBSan, **54/54** mutasi, **10/10** ESP32 builds, serta audit Xtensa deterministik.
- **Pass 2 (`READY FOR LOCAL REVIEW`):** Verifikasi independen langsung atas revisi final di disk dan manifest SHA-256 (`142/142` source & `11/11` evidence cocok 100%) → **16/16 temuan Pass 1 `CLOSED`**, **0 Critical · 0 Important · 1 Minor non-blocking fail-closed (`M2-01`)**:
  - **`M2-01` (`FaultSupervisor.cpp:717-721`, retained/non-blocking):** Ketika `OrangeSorter` masuk `SystemState::Fault` via C-01 generic latch (`hardwareFaultLatched == false`), penugasan kode `InterlockViolation` membuat `containment.allowWireCleanup = false` secara ketat fail-closed (memicu `abandon()` aman daripada Wire I/O yang berisiko). Tidak melanggar invariant keselamatan apa pun; dapat dipoles di fase integrasi penuh bila restore TCS34725 pasca-stop ingin dibedakan dari `InterlockViolation`.

---

## 8. Gap Inventory Full Software Integration (§13), Risiko Residual & Rollback Aman

1. **Gap Inventory Full Software Integration & Deployment Readiness:** Tersimpan lengkap di [`003-full-software-integration-gap-inventory.md`](003-full-software-integration-gap-inventory.md) mencakup seluruh 16 item wajib (`G01`–`G16`), audit & bukti uji ordering invariant `SortingOutcomePipeline::displayView()` vs `OfflineRecordQueue::stepSync()`, serta analisis alternatif arsitektur minimal untuk blocking `blynkkk/Blynk@1.4.0` (`Alt-B1`–`Alt-B3` termasuk kendala `running_ == true` / `5 ms` gap pada armed `Idle`) dan armed OLED refresh (`Alt-O1`–`Alt-O3`).
2. **Risiko Residual Stage 16:**
   - Seluruh window `JamDetectionPolicy` bersifat provisional (`STD-CAL-01`) hingga dikalibrasi secara empiris di ramp fisik `14°` (`E16-01`–`E16-06`).
   - BOM terkunci tidak memiliki sensor posisi poros servo, torsi, arus stall, sensor jatuh wadah W1/W2/W3, atau hardware E-STOP; **software stop bukan hardware E-STOP** dan **power loss safety tidak dapat dijamin hanya melalui firmware**.
   - Production timing gate tetap **`OPEN`** dan `src/main.cpp` tetap **`DISARMED`**.
3. **Rollback Aman:** Terisolasi penuh pada `FaultSupervisor.{hpp,cpp}`, `test_fault_handling/*`, dan 1 token pada `platformio.ini:95`.

---

## 9. Handoff & Langkah Berikutnya

- **Status Saat Ini:**
  - Stage 15: **`LOCAL ACCEPTED AND ARCHIVED`** ([`016-stage-15-offline-queue/final/README.md`](../016-stage-15-offline-queue/final/README.md)).
  - Stage 16: **`READY FOR LOCAL REVIEW`** *(arsip `artifact/017-stage-16-failure-jam/final/` **sengaja belum dibuat** menunggu acceptance eksplisit Doni)*.
  - Gap Inventory Full Software Integration & Deployment Readiness: **TERSEDIA** ([`003-full-software-integration-gap-inventory.md`](003-full-software-integration-gap-inventory.md)).
- **Usulan Tepat Satu Langkah Berikutnya:**
  - Menunggu review & keputusan eksplisit Doni atas **Stage 16** (`ACCEPT STAGE 16 LOCAL IMPLEMENTATION AND VERIFICATION`), dilanjutkan pengarsipan `artifact/017-stage-16-failure-jam/final/` sesuai `STD-ARTIFACT-01`, lalu persetujuan keputusan desain (`Alt-B1` vs `Alt-B3`, `Alt-O1` vs `Alt-O2`, dan `[env:timing_14_blynk]`) sebelum memasuki fase **Full Software Integration & Deployment Readiness**.
- **File Wajib Dibaca Agent Penerus:**
  - [`artifact/README.md`](../README.md)
  - [`artifact/017-stage-16-failure-jam/000-checkpoint.md`](000-checkpoint.md)
  - [`artifact/017-stage-16-failure-jam/001-plan.md`](001-plan.md)
  - [`artifact/017-stage-16-failure-jam/002-empirical-protocol.md`](002-empirical-protocol.md)
  - [`artifact/017-stage-16-failure-jam/003-full-software-integration-gap-inventory.md`](003-full-software-integration-gap-inventory.md)
  - [`artifact/017-stage-16-failure-jam/004-local-implementation-and-review.md`](004-local-implementation-and-review.md)
  - [`code_hardware/include/application/FaultSupervisor.hpp`](../../code_hardware/include/application/FaultSupervisor.hpp)
  - [`code_hardware/src/application/FaultSupervisor.cpp`](../../code_hardware/src/application/FaultSupervisor.cpp)
