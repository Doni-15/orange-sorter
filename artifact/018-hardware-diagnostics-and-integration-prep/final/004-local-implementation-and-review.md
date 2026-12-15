# Full Software Integration & Interactive Hardware Diagnostics (`STD-DIAG-01`) — Final Implementation, Remediation & Independent Review Report (`018`)

## 1. Metadata, Status & Baseline

- **Waktu penyusunan:** `2026-12-14T14:15:00+07:00` (WIB)
- **Agent / Runtime:** Antigravity CLI (`agy`) · Native inline execution + independent read-only `research` reviewer (Pass 1, Pass 2, dan Focused Confirmation Pass 3)
- **Stage / Jenis Pekerjaan:** Full Software Integration (`Alt-B3 + Alt-B2` Core-0 static TLS-only worker, `Alt-O1` 1-Wire-tx/slot incremental OLED, `[env:timing_14_blynk]`, complete boot-`DISARMED` production composition, single-source `.ino` export) + Interactive Hardware Diagnostics (`STD-DIAG-01`, `[env:hardware_diagnostics]`) + Remediasi Penuh Pass 1 (19 temuan) & Pass 2 (`I2-01` + `M2-01`–`M2-05`) + Verifikasi Gate Final (`18r3-*`)
- **Status Akhir:** **`FULL SOFTWARE INTEGRATION & DEPLOYMENT READINESS — READY FOR LOCAL ACCEPTANCE`** *(Overall: **`PARTIAL`** — seluruh local software verification gates **`VERIFIED`**, Wokwi runtime **`NOT RUN`**, physical timing / calibration `Stage 5B` / actual RF model `Stage 8B` / live Blynk / academic `Stage 17–18` tetap **`PENDING_PHYSICAL_VALIDATION`**)*
- **Arsip Final Paket `018`:** Belum dibuat (`artifact/018-hardware-diagnostics-and-integration-prep/final/` belum ada) — menunggu keputusan penerimaan lokal Doni sesuai instruksi §6.
- **Baseline Aktual:**
  - Repository: `Doni-15/orange-sorter` · Branch: `master` · HEAD: `89e05c1a25a2f7be879b9d2321c39224c37d5be2`
  - Working tree: Memuat seluruh implementasi Stage 1–16 + Milestones A–F + remediasi Pass 1 & Pass 2 (`164` file tercatat pada [`evidence/18r3-source.sha256`](evidence/18r3-source.sha256)); dua file pengguna (`watch_20261214-082912`, `watch_20261214-082913`) dipertahankan utuh; seluruh `15/15` arsip historis `final/SHA256SUMS` Stage 0–16 utuh tanpa perubahan; `Secrets.hpp` tidak ada pada disk dan tidak ter-track di Git.
  - Gates Terkunci: Production timing gate **`OPEN`** · Production firmware **`DISARMED`** · Kalibrasi **`CalibrationOrigin::Provisional`** · Model RF **`ModelNotReady`**.
- **Persetujuan Doni yang Direkam:**
  1. `APPROVE` Opsi 1B (`Alt-B3 + Alt-B2`), Opsi 2A (`Alt-O1`), `[env:timing_14_blynk]`, `[env:hardware_diagnostics]` (`STD-DIAG-01`) — `EXECUTE APPROVED FULL SOFTWARE INTEGRATION AND INTERACTIVE HARDWARE DIAGNOSTICS`.
  2. `APPROVE REMEDIATION — TASKS 1–7` terhadap [`003-review-pass1-and-remediation-plan.md`](003-review-pass1-and-remediation-plan.md) beserta keputusan teknis `I-07` (APPROVED), `I-02` (CONDITIONALLY APPROVED — 1 Wire tx/slot + RAII restore + audit hidden I²C), `I-08` (APPROVED — TLS-only), `I-01` (APPROVED — `FaultSupervisor::disarm()`), dan mandat remediasi targeted + Pass 2/Pass 3 confirmation.
- **Skill yang Digunakan:** `using-superpowers`, `writing-plans`, `receiving-code-review`, `systematic-debugging`, `test-driven-development`, `verification-before-completion`, `requesting-code-review`, `conversations` (seluruhnya dibaca penuh dan diterapkan manual/native sesuai aturan proyek).

---

## 2. Ringkasan Arsitektur & Batas Pekerjaan

### A. Scope Terimplementasi (Software-First, Terverifikasi Lokal)
1. **Isolated `[env:timing_14_blynk]` & Actual Vendor Headers (`G04`, `G06`):** `TimingHistogram.hpp`, `test/hardware/timing_14_blynk.cpp`, kompilasi bersih `<BlynkSimpleEsp32_SSL.h>` (`blynkkk/Blynk@1.4.0`) dengan `NO_GLOBAL_BLYNK`, `BLYNK_RUN_YIELD() = vTaskDelay(pdMS_TO_TICKS(1))`, `BoundedFixtureClientSecure` (`setConnectionTimeout(2000)` + `setTimeout(2000)` + `setHandshakeTimeout(2)`), dan `connectBounded(4500 ms)`.
2. **Core-0 Static TLS-Only Network Worker (`Alt-B3 + Alt-B2`, `G03`, `G05`, `G07`):** Lock-free `SpscRingBuffer.hpp`, `NetworkWorkerBridge.{hpp,cpp}` (`0` `__atomic_*` helper Xtensa, `0` heap/exceptions, post-drain heartbeat refresh, `workerGeneration_` stamping pada remote V4, mid-loop `syncWorkerGeneration()` saat control ring penuh), dan `Esp32NetworkWorker.{hpp,cpp}` (1 static task `os_net_c0` pinned Core 0, stack statis `6.144 B`, menolak `useTls == false` fail-closed, mempertahankan verifikasi CA + hostname tanpa `setInsecure()`, gerbang `SNTP_SYNC_STATUS_COMPLETED`, `BlynkIncomingV4Tracker` dengan connecting-phase `retained=true`, sticky 49,7-day latch, dan skip-0 `nextSeq` rollover).
3. **Incremental / Page-Sliced OLED Refresh (`Alt-O1`, `G08`):** `Display.{hpp,cpp}` + `SortingOutcomePipeline.{hpp,cpp}` menggunakan 64-bit dirty chunk mask (`16 B` @ `100 kHz` I²C), ketat **`<= 1` Wire transaction per scheduling slot** (Slot A addressing `8 B ≈ 0,72 ms` pada `Wire.setTimeOut(2)`; Slot B data `18 B ≈ 1,62 ms` pada temporary `ScopedWireTimeout(3)` yang dipulihkan unconditional RAII ke `2 ms` di seluruh jalur keluar/error; cold init `Display::begin()` `50 ms`), invalidasi `addressWindowPrepared_` saat preemption mid-pair, serta pelacakan `frameSequence_` + `invalidateDisplayStage()`.
4. **Full Application Composition (`G01`, `G02`, `G09`, `G10`, `G11`, `G12`):** `OrangeSorter(ProductionBindingTag, ...)`, `ProductionApplication.{hpp,cpp}`, `FaultSupervisor::disarm()`, dan `src/main.cpp` lengkap yang boot **`DISARMED`**, menyinkronkan `requestArm()` melalui `attemptRecovery()` tanpa pernah menghapus fault latch diam-diam, merefresh `obs` post-tick sebelum `buildLiveStatus()`, mempropagasi remote `V4=0` pada tick yang sama, menjaga 1:1 `displayView()` lockstep, dan memperbarui readiness gates di `loop()` tanpa hidden I²C probe (tidak pernah memanggil `ColorSensor::isReady()`).
5. **Interactive Hardware Diagnostics (`STD-DIAG-01`, `[env:hardware_diagnostics]`, `G17`):** `HardwareDiagnostics.{hpp,cpp}` + `test/hardware/hardware_diagnostics.cpp` (menu `00`–`18` & `12S`), nol gerak aktuator saat boot (`gServosDisarmedAtBoot` di-latch sekali di `setup()`), checklist keselamatan 3-langkah sebelum gerak servo, interlock S2 ketat (`s1ClosedOperatorConfirmed_ && gateReady && Closed && !gateMoving`, invalidasi otomatis pada fault/abort/reset/perubahan posisi, nol gerak otomatis S1), containment nyata `applyDiagnosticActuatorContainment()` (`holdCommand()` tanpa `detach()` / blind close), deteksi fault mid-motion (`ActuatorFault`), Menu `11` deferred `CloudClient::begin()` pasca konfirmasi isolated device `Y` + `ActiveState::PollingBlynk`, Menu `15` non-blocking preemptible oleh `00` Abort dengan containment saat timeout, sensor raw-only jujur, AI `12` jujur `BLOCKED` (`ModelNotReady`), CSV 9-kolom, dan eksklusi total (`0/7`) dari production ELF.
6. **Deployment Readiness Deliverables & `.ino` Export (`G12`–`G16`):** [`002-deployment-readiness-and-operator-guide.md`](002-deployment-readiness-and-operator-guide.md), [`code_hardware/docs/11-requirements-traceability.md`](../../../code_hardware/docs/11-requirements-traceability.md), [`code_hardware/scripts/export_arduino_ino.py`](../../../code_hardware/scripts/export_arduino_ino.py) + unit test, serta [`code_hardware/scripts/check_xtensa_integrity.py`](../../../code_hardware/scripts/check_xtensa_integrity.py) (termasuk audit relokasi `.text` permanen untuk `NetworkClient::setConnectionTimeout`).

### B. Non-Goals & Batasan yang Dipertahankan
- Tidak ada flashing, arming, physical bench, `git commit`/`push`/`merge`/branch/worktree baru, perubahan BOM/GPIO/wiring/OpenGL/vendor library/business rules, maupun penciptaan `Secrets.hpp`.
- Seluruh bukti pra-remediasi Pass 1 (`evidence/18-*`) dan Pass 2 (`evidence/18r2-*`) serta `15/15` arsip historis Stage 0–16 (`final/SHA256SUMS`) dipertahankan utuh tanpa ditimpa.

---

## 3. Disposition Seluruh Temuan Independent Review (Pass 1, Pass 2 & Pass 3)

### A. Pass 1 Findings — 19/19 CLOSED (4 Critical, 8 Important, 7 Minor)
- **Reviewer Pass 1:** Independent read-only `research` subagent (`323cf121-b50d-449f-a333-c674dc871525`, verdict awal: `NEEDS REMEDIATION`).

| ID | Severity | Ringkasan Defect Pass 1 | Remediasi Aktual & Bukti Penutupan (`18r3`) | Status |
|---|---|---|---|---|
| **C-01** | Critical | `hwApplyContainment()` tidak memanggil `holdCommand()` saat `00` Abort di tengah ramp | Ekstrak `applyDiagnosticActuatorContainment()` di `HardwareDiagnostics.{hpp,cpp}` (`holdCommand()`, nol detach/blind close); delegasi di `hardware_diagnostics.cpp:207-216`; uji real `GateActuator` & `SortingActuator` S1+S2 (`test_hardware_diagnostics/test_main.cpp:584-703`, `M40`) | **CLOSED** |
| **C-02** | Critical | `gCloud.begin()` auto-connect saat `setup()` + `PollingBlynk` dead code | Validasi kredensial read-only di `setup()`; tunda `gCloud.begin()` ke `hwStartBlynkProbe()` pasca konfirmasi `Y` Menu `11`; implementasi `ActiveState::PollingBlynk` + `stopBlynkDiag` + fast-fail `BlynkAuthFailed`; uji real `NetworkTimeService`+`CloudClient`+`NetworkWorkerBridge` (`test_hardware_diagnostics/test_main.cpp:705-917`) | **CLOSED** |
| **C-03** | Critical | `002-deployment-readiness-and-operator-guide.md:45` menulis `GPIO 13/14` (salah) | Diperbaiki menjadi `GPIO 23` (`S1`) dan `GPIO 19` (`S2`), cocok SSOT `Pins.hpp:25-36` di seluruh dokumen | **CLOSED** |
| **C-04** | Critical | `BLYNK_RUN_YIELD` spin-wait (TWDT Core 0), 30 s handshake/socket timeout, & retained `V4` saat handshake | `NO_GLOBAL_BLYNK`, `BLYNK_RUN_YIELD() = vTaskDelay(1)`, `BLYNK_TIMEOUT_MS 2000UL`, `BoundedWiFiClientSecure` (`setConnectionTimeout(2000)` + `setTimeout(2000)` + `setHandshakeTimeout(2)`), `connectBounded(4500 ms)` + `BLYNK_CONNECTED()` + `BlynkIncomingV4Tracker` (juga di `timing_14_blynk.cpp`); relokasi `.text` terverifikasi `BOUNDED_TLS_SOCKET_TIMEOUT_RELOC_OK (2/2)` (`M33`, `I2-01`) | **CLOSED** |
| **I-01** | Important | Split-brain `ProductionApplication::requestArm()` vs `FaultSupervisor::snapshot_.disarmed` | Tambah `FaultSupervisor::disarm()` (pertahankan fault latch & pending outcome); hubungkan `requestArm()` ke `attemptRecovery()` (tolak fail-fast bila `hasLatchedFault()`); recompute `effectivePermission_` same-tick pasca `cloud.tick()` (`M37`, `M38`) | **CLOSED** |
| **I-02** | Important | `main.cpp` tanpa `Wire.setTimeOut(...)` (50 ms default melanggar Option A) | Cold init `Display::begin()` `50 ms` → kunci `Wire.setTimeOut(2u)` di `main.cpp:357`; pecah `Display::stepIncrementalFlush()` ketat `<= 1` Wire tx/slot (Slot A `8 B @ 2 ms`, Slot B `18 B @ RAII 3 ms -> 2 ms` pada seluruh exit/error); preemption bersihkan `addressWindowPrepared_`; nol hidden I²C probe di `loop()` (`M34`, `M35`) | **CLOSED** |
| **I-03** | Important | `port*Poll()` menguras `statusToCore1_` dengan `nullptr`, mencegah refresh `lastHeartbeatObservedMs_` | Refresh `lastHeartbeatObservedMs_` dipindah ke luar loop `tryPop` saat `cachedStatus_.heartbeat != 0u` (`NetworkWorkerBridge.cpp:49-57`, `M31`) | **CLOSED** |
| **I-04** | Important | `pushIncomingRemoteCommand()` menandai `generation_` Core 1 alih-alih `workerGeneration_` | Diubah ke `pkt.generation = workerGeneration_` (`NetworkWorkerBridge.cpp:322`, `M32`) | **CLOSED** |
| **I-05** | Important | OLED tidak me-re-stage summary pasca `FAULT:` atau `Display::begin()` ulang | Inkremen `frameSequence_` di `Display::begin()`; tambah `invalidateDisplayStage()` & `lastStagedDisplayFrameSeq_` di `SortingOutcomePipeline`; re-stage otomatis saat keluar layar fault (termasuk 0-fruit) (`M36`) | **CLOSED** |
| **I-06** | Important | `hwRunOled` meloloskan `colorCoexistenceOk=true` saat `TCS34725` absen; `hwRunColor` buang error avg; shadow `gOledInitialized` | Syaratkan `gColorInitialized && readRaw() == Ok`; propagasi error `readAveraged(10)`; gunakan `gDisplay.isInitialized()` langsung (`hardware_diagnostics.cpp:228-278`) | **CLOSED** |
| **I-07** | Important | Fault mid-motion dianggap selesai, `Detached` tidak blok S2, Menu `17` dinamis, Menu `15` blocking 5 s | S2 wajib `s1ClosedOperatorConfirmed_ && gateReady && Closed && !gateMoving` (nol auto-move S1, invalidasi kontinu); mid-motion fault → `FAIL` `ActuatorFault`; `gServosDisarmedAtBoot` di-latch di `setup()`; Menu `15` non-blocking `RunningControlledCycle` (`M41`, `M42`) | **CLOSED** |
| **I-08** | Important | Stale pre-tick `obs.sorterState`, `useTls==false` diabaikan, NTP RTC hangat, `gReadiness` statis | Refresh post-tick `obs` (`M39`); tolak `useTls==false` fail-closed (CA+hostname aktif, nol deadlock NTP/TLS); wajib `SNTP_SYNC_STATUS_COMPLETED`; tambah `refreshReadinessGates()` non-I²C di `main.cpp:316-325` | **CLOSED** |
| **M-01**–**M-07** | Minor (7) | Keys `Failure Reason`, 3-step servo checklist, exact RAM/Flash, komentar ring-full, `nextSeq` skip-0 & 49,7-day rollover, konsistensi cek placeholder, trailing `\|` & klarifikasi `-c` `.ino` | Seluruh 7/7 diselesaikan dan diverifikasi Pass 2 & Pass 3 pada source, test, `002-deployment-readiness-and-operator-guide.md`, dan `11-requirements-traceability.md` | **CLOSED** |

### B. Pass 2 Findings & Focused Confirmation Pass 3 — 6/6 CLOSED (0 Critical, 1 Important, 5 Minor)
- **Reviewer Pass 2 & Pass 3:** Independent read-only `research` subagent (`bee8dba3-18a3-4e34-97cf-27c1bf1b1adc`).
  - Pass 2 (`18r2-*`): **0 Critical, 1 Important (`I2-01`), 5 Minor (`M2-01`–`M2-05`)**.
  - Pass 3 (`18r3-*`): **`PASS` — 0 Critical, 0 Important** (seluruh `I2-01` + `M2-01`–`M2-05` terkonfirmasi **`CLOSED`**).

| ID | Severity | Temuan Pass 2 | Remediasi & Bukti Konfirmasi Pass 3 (`18r3`) | Status |
|---|---|---|---|---|
| **I2-01** | Important | Pada ESP32 Arduino Core 3.x, `WiFiClientSecure::setTimeout()` memanggil `Stream::setTimeout()`, menyisakan `NetworkClient::_timeout = 30,000 ms` | Panggil `WiFiClientSecure::setConnectionTimeout(2000u)` + `setTimeout(2000u)` + `setHandshakeTimeout(2u)` di konstruktor & override pada `Esp32NetworkWorker.cpp:42-60` & `timing_14_blynk.cpp:48-64`; terbukti langsung melalui `xtensa-esp32-elf-objdump -r -C` & audit permanen `check_xtensa_integrity.py:353-388` (`BOUNDED_TLS_SOCKET_TIMEOUT_RELOC_OK (2/2)`) | **CLOSED** |
| **M2-01** | Minor | Timeout TLS handshake (`3 s`) > loop outer `connectBounded` (`2.5 s`) | Penyelarasan anggaran: `kBlynkSocketTimeoutMs=2000u`, `kBlynkTlsHandshakeTimeoutSec=2u`, `kBlynkConnectTimeoutMs=4500u` (`< 5,000 ms` `BlynkRuntimeConfig`) dengan `static_assert` & unit test (`Esp32NetworkWorker.hpp:103-110`, `timing_14_blynk.cpp:44-46`) | **CLOSED** |
| **M2-02** | Minor | Race saat `controlToWorker_` penuh dan `ResetSession` ter-drop di tengah loop `stepWorker()` | Ekstrak `syncWorkerGeneration(curGen)` dan panggil di dalam loop drain `controlToWorker_` sebelum dispatch (`NetworkWorkerBridge.cpp:340-365`; uji `test_control_queue_full_reset_syncs_worker_generation_before_new_command`, `M43`) | **CLOSED** |
| **M2-03** | Minor | Timeout Menu `15` `RunningControlledCycle` tidak memanggil `applyContainment()` / invalidasi S1 | Invalidasi `s1ClosedOperatorConfirmed_ = false` + `evaluateStateContainment()` + `applyContainment()` saat timeout (`HardwareDiagnostics.cpp:1158-1178`, `M44`) | **CLOSED** |
| **M2-04** | Minor | Menu `06` butuh 2 retest setelah `ColorSensorError::ReadFailed` | Bersihkan `gColorInitialized = false` juga pada `ColorSensorError::ReadFailed` (`hardware_diagnostics.cpp:235-239`) | **CLOSED** |
| **M2-05** | Minor | Banner OLED fault tidak melacak `frameSequence` jika `Display::begin()` dipanggil ulang | Lacak `lastStagedFaultFrameSeq_` terhadap `display.incrementalStats().frameSequence` (`ProductionApplication.{hpp,cpp}`, `M45`) | **CLOSED** |

- **Catatan Non-Blocking Pass 3 (Informasional):** `code_hardware/test/hardware/timing_14_blynk.cpp:288` masih mencetak teks bantuan Serial `bounded Blynk.connect(2500ms)` meskipun `kBoundedBlynkConnectTimeoutMs = 4500u` pada baris 44. Sengaja tidak disentuh pasca Pass 3 agar provenance biner `18r3-*` tetap 100% cocok dengan revisi yang diaudit; dapat diperbarui saat sesi bench fisik `timing_14_blynk`.

---

## 4. Bukti Verifikasi Fresh Final (`18r3-*`) & Rekonsiliasi Bukti Historis

Seluruh perintah di bawah dijalankan **fresh** pada revisi final `18r3` dengan exit code **`0`**:

| Gate Verifikasi | Perintah Aktual | Exit Code | Hasil Fresh Terukur | Jenis Uji | File Bukti |
|---|---|---|---|---|---|
| Python Script Unit Tests (std & `-O`) | `python3 -u -B -m unittest -v` (`test_check_xtensa_integrity.py` & `test_export_arduino_ino.py`, standar & `-O`) | `0` | **`15/15` ×2 + `7/7` ×2 PASS** (`44/44` eksekusi) | Host / Static | [`18r3-scripts-tests.txt`](evidence/18r3-scripts-tests.txt) |
| Full Native Regression | `pio test -d code_hardware -e native` | `0` | **`353/353 PASS`** (`23/23` suite; baseline 319 + 34 baru) | Native | [`18r3-native.txt`](evidence/18r3-native.txt) |
| Full ASan/UBSan (`-Wall -Wextra -Werror -Wshadow`) | `bash code_hardware/scripts/verify_native_sanitizers.sh` | `0` | **`353/353 PASS`** (`0` leaks, `0` UB, `0` warnings) | Native Sanitizer | [`18r3-sanitizer.txt`](evidence/18r3-sanitizer.txt) |
| Expanded Targeted Mutation Testing | `timeout 360 python3 -u -B .../check-18r3-mutations.py` | `0` | **`45/45` detected, `0` survivors, `0` errors** | Native Mutation | [`18r3-mutations.txt`](evidence/18r3-mutations.txt) |
| All 12 ESP32 Builds (incl. vendor headers) | `pio run -d code_hardware -e <env>` (`12` env) | `0` | **`12/12 SUCCESS`**, **`0` project warnings** | Target Build | [`18r3-build.txt`](evidence/18r3-build.txt) |
| Permanent Xtensa Integrity, Relocation, RAM/Stack & Archives | `timeout 180 python3 -u -B code_hardware/scripts/check_xtensa_integrity.py` | `0` | `9/9` zero-heap `.o`, **`BOUNDED_TLS_SOCKET_TIMEOUT_RELOC_OK (2/2)`**, `11/11` prod ELF, `0/7` diag leak, `14/14` Xtensa `sizeof`, `15/15` archives OK, `NO_SECRETS_TRACKED_OR_PRESENT_OK` | Target ELF / Static | [`18r3-integrity.txt`](evidence/18r3-integrity.txt) |
| Single-Source `.ino` Export + Per-Unit Xtensa `-c` Compile Check | `export_arduino_ino.py` → `sha256sum -c EXPORT_SHA256SUMS.txt` → `xtensa-esp32-elf-g++ -c` (`-I<sketch_dir>` only) | `0` | **`EXPORT_SHA256SUMS_OK`** & **`28/28` units PASS (`0` errors, `0` warnings)** | Target Per-Unit Compile | [`18r3-ino-compile-check.txt`](evidence/18r3-ino-compile-check.txt) |
| Wokwi Runtime / Physical ESP32 Bench / Live Blynk | — *(di luar izin software-first)* | N/A | **`NOT RUN` / `PENDING_PHYSICAL_VALIDATION`** | Physical / Hosted | Protokol di [`002-deployment-readiness-and-operator-guide.md`](002-deployment-readiness-and-operator-guide.md#8-empirical-verification-checklist-target-esp32-nyata--status-pending_physical_validation) |

### Ringkasan Ukuran Target ESP32 & Stack/Sizeof Xtensa (`18r3-build.txt` & `18r3-integrity.txt`)
- **`esp32doit-devkit-v1` (Produksi Terintegrasi, `DISARMED`):** `RAM 23.7% (77,772 B / 327,680 B)` · `Flash 87.2% (1,142,425 B / 1,310,720 B)` · `11/11` modul inti hadir · `0/7` simbol diagnostik bocor.
- **`hardware_diagnostics` (`STD-DIAG-01`):** `RAM 25.1% (82,292 B / 327,680 B)` · `Flash 87.0% (1,140,785 B / 1,310,720 B)`.
- **`timing_14_blynk` (Fixture Vendor Header & Timing):** `RAM 16.7% (54,580 B / 327,680 B)` · `Flash 77.3% (1,012,573 B / 1,310,720 B)`.
- **Max Xtensa Stack Frames (`-fstack-usage`, 100% static):** `FaultSupervisor = 224 B`, `NetworkWorkerBridge = 512 B`, `ProductionApplication = 576 B`, `Display = 96 B`, `HardwareDiagnostics = 1,248 B`.
- **Xtensa `sizeof` (`14/14`):** `CombinedStage11To16 = 18,040 B`, `NetworkWorkerBridge = 4,952 B`, `ProductionApplication = 256 B`, `Display = 1,080 B`, `HardwareDiagnostics = 5,452 B`.
- **Catatan Heap Runtime:** Modul aplikasi inti terbukti `0` simbol heap/exception pada `.o`; alokasi heap dinamis milik library `WiFi`/`mbedTLS`/`Blynk` tetap wajib diukur terpisah di ESP32 fisik (`ESP.getFreeHeap()` & `ESP.getMinFreeHeap()`, `uxTaskGetStackHighWaterMark()`).

### Rekonsiliasi Provenance & Integritas Checksum (Tanpa Menimpa Histori)
- **`evidence/18r3-source.sha256`:** **164/164 MATCH** *(revisi final terkonfirmasi Pass 3)*
- **`evidence/18r3-binaries.sha256`:** **6/6 MATCH** *(ELF & BIN segar `esp32doit-devkit-v1`, `hardware_diagnostics`, `timing_14_blynk`)*
- **`evidence/18r3-evidence.sha256`:** **10/10 MATCH** *(seluruh bukti `18r3-*.txt` + `check-18r3-mutations.py`)*
- **`evidence/18r2-evidence.sha256` *(Pass 2 historis dipertahankan)*:** **10/10 MATCH**
- **`evidence/18-evidence.sha256` *(Pass 1 historis dipertahankan)*:** **29/29 MATCH**
- **`artifact/**/final/SHA256SUMS` *(Stage 0–16 historis)*:** **15/15 ARCHIVE_OK**

---

## 5. Status Gap Inventory (`G01–G17`) & Risiko Tersisa

- **Tertutup Lokal (`14` gap):** `G01` (`DISARMED`), `G02`, `G03`, `G04`, `G05`, `G06`, `G07`, `G08`, `G09`, `G10` (`NATIVE`), `G12`, `G15`, `G16`, `G17`.
- **Terverifikasi Statis, Menunggu Runtime Fisik (`1` gap):** `G11` (RAM/Flash/sizeof/stack statis terukur; heap dinamis TLS & stack HWM `os_net_c0` / `loopTask` menunggu eksekusi ESP32 nyata).
- **Terbuka Secara Jujur Menunggu Gate Non-Software (`2` gap):** `G13` (`Stage 5B` kalibrasi fisik warna/EC-01/endpoint servo, termasuk promosi validasi `FruitPresenceTracker::validConfiguration()` dari `Synthetic` ke `Physical`) dan `G14` (`Stage 8B` handoff model RF aktual `RfModel.hpp` + golden vectors dari tim AI).
- **Risiko / Batasan Utama:**
  - Kompilasi target dan uji native/ASan/mutasi **bukan** bukti kelulusan timing Option A fisik, jitter interupsi dual-core, akurasi sensor/RF, maupun kelulusan akademik (`AT-04` 15 jeruk, `AT-05` offline, `AT-06` 30 jeruk).
  - Nilai `Wire.setTimeOut` (`50 ms` cold init / `2 ms` runtime / temporary `3 ms` OLED data chunk) dan `kBlynk*Timeout` (`2 s` socket / `2 s` TLS / `4.5 s` connect) bersifat provisional sampai dikualifikasi secara empiris pada ESP32 fisik.
  - Verifikasi `.ino` lokal mencakup per-unit `xtensa-esp32-elf-g++ -c` (`28/28` unit); full Arduino IDE preprocessing & linking (`arduino-cli compile`) perlu dijalankan saat pengemasan akhir di lingkungan Arduino IDE.

---

## 6. Handoff & Langkah Berikutnya

- **Status Saat Ini:** **`FULL SOFTWARE INTEGRATION & DEPLOYMENT READINESS — READY FOR LOCAL ACCEPTANCE`**.
- **Menunggu Keputusan Doni:** Peninjauan & penerimaan lokal paket `018` (untuk kemudian membuat arsip terverifikasi `artifact/018-hardware-diagnostics-and-integration-prep/final/` dengan `SHA256SUMS` apabila disetujui), **atau** arahan perubahan tambahan bila ada.
- **Tepat Satu Usulan Pekerjaan Berikutnya (Setelah Penerimaan Lokal `018` & Pengarsipan Final):**
  - **Opsi Fisik Pertama (jika hardware & izin bench tersedia):** Eksekusi bertahap **Electrical Preflight + Flashing & Commissioning `[env:hardware_diagnostics]` (`STD-DIAG-01`)** lalu **`[env:timing_10a]` + `[env:timing_14_blynk]`** untuk validasi empiris Option A & Core-0/OLED coexistence (sebagai prasyarat penutupan Timing Gate `10C` dan `Stage 5B`).
  - **File Wajib Dibaca Agent Penerus:** [`artifact/README.md`](../../README.md), [`004-local-implementation-and-review.md`](004-local-implementation-and-review.md), [`002-deployment-readiness-and-operator-guide.md`](002-deployment-readiness-and-operator-guide.md), [`000-checkpoint.md`](000-checkpoint.md), dan [`evidence/18r3-evidence.sha256`](evidence/18r3-evidence.sha256).
