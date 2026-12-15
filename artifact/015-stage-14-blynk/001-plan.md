# Stage 14 — Blynk Cloud Integration (`V0–V14` & Remote Auto-Mode Safety): Targeted Implementation Plan

**Waktu:** `2026-12-13T22:42:00+07:00` (WIB)  
**Agent / Runtime:** Antigravity CLI (`agy`) · Native inline execution  
**Status:** `APPROVED FOR LOCAL IMPLEMENTATION` (otorisasi eksplisit Doni: `APPROVE STAGE 14 — BLYNK CLOUD INTEGRATION`, berbasis `STD-DEV-01`, `STD-CAL-01`, `STD-DEPLOY-01`, `STD-TEST-01`–`08`, `STD-ARTIFACT-01`)  
**Baseline:** `Doni-15/orange-sorter`, branch `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`. Stage 0–9, 10A, 10B, 11, 12, dan 13 `LOCAL ACCEPTED AND ARCHIVED` (251/251 native & ASan/UBSan PASS, 10/10 ESP32 builds SUCCESS). Production timing gate `OPEN`, firmware produksi `DISARMED`.

---

## 1. Audit Library Terkunci `blynkkk/Blynk@1.4.0` & Implikasi Option A

Inspeksi read-only langsung pada `code_hardware/.pio/libdeps/esp32doit-devkit-v1/Blynk/src/`:

1. **`Blynk.begin()` (`BlynkSimpleEsp32.h:36-47, 71-80`; `BlynkSimpleEsp32_SSL.h:65-76, 104-114`):** Memanggil `connectWiFi()` dengan loop blocking tak terbatas `while (WiFi.status() != WL_CONNECTED) { BlynkDelay(500); }` lalu `while(this->connect() != true) {}`. **DILARANG KERAS** pada runtime non-blocking.
2. **`Blynk.connect(timeout)` (`BlynkProtocol.h:50-60`):** Blocking loop `while ((state != CONNECTED) && (BlynkMillis() - started < timeout)) { run(); }` dengan default `BLYNK_TIMEOUT_MS * 3 = 18,000 ms`. **DILARANG** pada control tick.
3. **`Blynk.config(...)` (`BlynkSimpleEsp32.h:55-61`, `BlynkProtocol.h:118-124`, `BlynkArduinoClient.h:49-52`):** Menyimpan pointer mentah `const char* auth` & `domain` tanpa menyalin → pemanggil wajib memiliki buffer tetap berumur panjang (Stage 14 `CloudClient` menyalin seluruh kredensial & host ke buffer internal tetap yang dibersihkan pada `reset()`).
4. **`Blynk.run()` (`BlynkProtocol.h:148-235`):**
   - Pada `state == CONNECTING` (`:220-230`), memanggil `conn.connect()` secara sinkron: DNS + TCP connect blocking hingga `BLYNK_TIMEOUT_MS = 6,000 ms` per port (`80` lalu fallback `8080` = hingga `12,000 ms`, `BlynkArduinoClient.h:54-74`), atau pada `BlynkSimpleEsp32_SSL.h:40` handshake TLS hingga **`30,000 ms`**.
   - `readHeader()` / `processInput()` (`BlynkProtocol.h:164-178, 300, 418`) memanggil `client->readBytes(...)` yang dapat memblokir hingga `6,000 ms`, menguras paket masuk tanpa batas iterasi (`while`), mengeksekusi callback `BLYNK_WRITE` secara sinkron, dan mengalokasikan `malloc(64)` yang tidak pernah dibebaskan pada `BLYNK_CMD_REDIRECT` (`:341`).
5. **`Blynk.virtualWrite(...)` → `sendCmd(...)` (`BlynkApi.h:114-122`, `BlynkProtocol.h:444-556`, `BlynkConfig.h:43, 53`):**
   - **Hazard Flood Spin-Wait:** `BLYNK_MSG_LIMIT = 15` (`1000 / 15 = 66 ms` per pesan). Jika beberapa `virtualWrite()` dipanggil beruntun dalam satu tick, `sendCmd()` (`BlynkProtocol.h:453-468`) masuk ke **blocking spin-wait `while (wait_time >= 0) { run(); }`** (`~850–930 ms` untuk batch 14 pin!). Oleh karena itu Stage 14 menerapkan rate-limiter ketat **`minWriteIntervalMs >= 100 ms`** (`<= 10 msg/s`, lebih aman dari batas `15 msg/s` Blynk@1.4.0 dan batas Free Plan) serta **`maxWritesPerTick = 1`** per slot jadwal.
   - **Batas Panjang Payload:** `BLYNK_MAX_SENDBYTES = 128` byte (`BlynkConfig.h:53`). Setelah header `"vw\011\0"`, payload teks `V11` Terminal Event Log dibatasi ketat **`<= 116` karakter** agar tidak pernah terpotong diam-diam oleh `BlynkParam`.
   - **Tidak Ada Delivery Confirmation:** `virtualWrite()`/`sendCmd()` mengembalikan `void` tanpa ACK aplikasi dari server Blynk Cloud. Keberhasilan submit transport lokal **tidak pernah** disamakan dengan konfirmasi penyimpanan di cloud.
6. **Keputusan Gate Timing:** Karena API TCP/TLS/socket library `Blynk@1.4.0` tidak dapat dibuktikan `<= 4,000 µs` secara lokal, adapter ESP32 target tetap terisolasi di belakang `BlynkTransportPort`, **Production timing gate tetap `OPEN`**, **firmware produksi tetap `DISARMED`**, dan kualifikasi empiris diatur oleh [`003-empirical-protocol.md`](003-empirical-protocol.md).

---

## 2. Audit Integritas Kompilasi Target ESP32 untuk Stage 11–14 (§11)

Inspeksi langsung `.pio/build/esp32doit-devkit-v1/src/` dan `platformio.ini`:
1. **`[env:esp32doit-devkit-v1]` (`build_src_filter = +<*>`):** Benar-benar mengompilasi seluruh `.cpp` di `code_hardware/src/` menggunakan cross-compiler **`xtensa-esp32-elf-g++`**, terbukti dari keberadaan objek ELF target:
   - Stage 11: `SortingEventLogger.cpp.o` (24 fungsi terdefinisi)
   - Stage 12: `SortingCounters.cpp.o` (5 fungsi) & `SortingOutcomePipeline.cpp.o` (9 fungsi)
   - Stage 13: `NetworkTimeService.cpp.o` (25 fungsi)
   - Stage 14: `src/cloud/CloudClient.cpp` → akan otomatis terkompilasi ke `CloudClient.cpp.o` pada `[env:esp32doit-devkit-v1]`!
2. **Isolasi Disarmed `firmware.elf`:** Karena `src/main.cpp` tetap disarmed (`git diff HEAD == 0`), linker (`--gc-sections`) membuang seluruh simbol Stage 10–14 dari `firmware.elf` (diverifikasi lewat `xtensa-esp32-elf-nm`).
3. **Kesenjangan yang Dicatat Jujur:** Tidak satu pun dari 10 environment ESP32 saat ini melakukan `#include <BlynkSimpleEsp32.h>` atau `<BlynkSimpleEsp32_SSL.h>` (grep `BlynkSimple|<Blynk` = `0` hasil), sehingga 10/10 build ESP32 membuktikan kompilasi target `CloudClient.cpp.o` (zero-heap/zero-exception), **bukan** kompilasi adapter vendor `BlynkSimpleEsp32*.h` maupun runtime Blynk aktual.
   - **Solusi Minimal yang Diusulkan (Menunggu Approval Jika Diinginkan Sebelum Stage 17):** Menambahkan satu fixture compile-only terisolasi (`test/hardware/timing_14_blynk.cpp` + `[env:timing_14_blynk]` dengan `NO_GLOBAL_BLYNK` dan placeholder `BLYNK_TEMPLATE_ID`/`BLYNK_TEMPLATE_NAME` non-produksi) tanpa menyentuh `[env:esp32doit-devkit-v1]` atau `main.cpp`. Di Stage 14 ini `platformio.ini` baris 1–90 dipertahankan identik byte-per-byte dengan arsip Stage 12/13 (hanya menambah `+<cloud/CloudClient.cpp>` pada baris 95 `[env:native]`).

---

## 3. Arsitektur Stage 14 (`CloudClient.hpp` + `src/cloud/CloudClient.cpp`)

### A. Kompatibilitas Kontrak Phase 0 & File Terdampak
- **Diubah:**
  - `code_hardware/include/cloud/CloudClient.hpp` — mempertahankan seluruh tipe & method Phase 0 (`ConnectionState`, `CloudError` nilai `0..4`, default ctor `CloudClient()`, `begin()`, `tick(uint32_t)`, `publishRecord(...)`, `enqueueOfflineRecord(...)`, `isAutoModeEnabled()`, `connectionState()`, `isOnline()`, `isTimeSynced()`) agar `main.cpp` dan `test_models_compile` tetap 100% kompatibel, sambil menambahkan kontrak lengkap Stage 14.
  - `code_hardware/platformio.ini` (baris 95 `[env:native]` saja: tambah `+<cloud/CloudClient.cpp>`).
- **Baru:**
  - `code_hardware/src/cloud/CloudClient.cpp`
  - `code_hardware/test/native/test_cloud_client/` (`Oracle.hpp`, `Behavior.hpp`, `Integration.hpp`, `test_main.cpp`)
  - `artifact/015-stage-14-blynk/` (`000-checkpoint.md`, `001-plan.md`, `002-dashboard-configuration-guide.md`, `003-empirical-protocol.md`, `004-local-implementation-and-review.md`, `evidence/`).
- **Sengaja Tidak Diubah:** Seluruh modul Stage 0–13 (`OrangeSorter`, `SortingEventLogger`, `SortingCounters`, `SortingOutcomePipeline`, `Display`, `NetworkTimeService`, `BlynkConfig.hpp`, `SystemConfig.hpp`, `SortingRecord.hpp`, `Secrets.hpp.example`, `main.cpp`), BOM/GPIO/wiring, `simulasi_opengl/`, dependency terkunci, dan seluruh 13 arsip final.

### B. Pemisahan 6 Status & Manajemen Koneksi Non-Blocking
- `BlynkStatusSnapshot` memisahkan tegas:
  1. `wifiConnected` (dari `NetworkStatusSnapshot` Stage 13)
  2. `internetStatus` (`Unknown` / `NtpReachable` / `NtpUnreachable` dari Stage 13)
  3. `ntpSynchronized` & `wallClockValid` (dari Stage 13)
  4. `blynkConnected` (`blynkState == BlynkConnectionState::Connected && wifiConnected`)
  5. `submittedWriteCount`, `submittedEventCount`, `partialBatchFailureCount` (submission transport lokal — **BUKAN** konfirmasi cloud)
  6. `deliveryConfirmationSupported` (`false` untuk `virtualWrite()` standar) & `confirmedDeliveryCount`
- State machine koneksi: `Uninitialized`, `ConfigInvalid`, `WaitingForWifi`, `Disconnected`, `Connecting`, `Connected`, `AuthFailed`, `BackoffWait`.
- Seluruh timer (`attemptStartedAccumMs_`, `backoffStartedAccumMs_`, `lastWriteAccumMs_`) berbasis `uint64_t monotonicAccumMs_` (aman terhadap rollover `uint32_t` dan regresi clock).
- Teardown transport 1:1 (`abortConnect`) saat timeout, `InvalidToken`, `ConnectFailed`, WiFi putus, `requestDisconnect()`, `reset()`, dan re-entrant `begin()`.
- Kredensial & host disalin ke buffer internal milik sendiri (`templateIdBuf_[33]`, `templateNameBuf_[65]`, `authTokenBuf_[65]`, `hostBuf_[65]`) dan di-scrub di `reset()`; menolak placeholder `"TMPL_REPLACE_ME"`, `"REPLACE_WITH_BLYNK_AUTH_TOKEN"`, spasi/kontrol pada token/templateId/host, dan `maxTickDurationUs > 4,000 µs`.

### C. Mapping Datastream `V0–V14` & Kejujuran Semantik
- Menggunakan `BlynkPins` SSOT (`V0–V14`) dan **satu `SortingCountersSnapshot`** (tidak pernah menghitung ulang counter).
- `V0/V5/V6` (RGB `uint16_t` 0..65535): hanya ditulis bila `hasColor && color.valid` — **tidak pernah** mengirim `0` saat measurement tidak tersedia.
- `V1` (`Diameter cm` double): konversi `mm / 10.0` dengan cek `std::isfinite` dan batas `(0.0, 150.0 mm]` (`(0.0, 15.0 cm]`); dihilangkan bila `!hasSize || !size.valid` atau invalid — tidak pernah mengirim `0.0` palsu.
- `V2` (`MaturityCategoryId` int `-1..2`), `V12` (`Kecil`/`Sedang`/`Besar`/`Unknown`), `V13` (`Ekonomis`/`Standar`/`Premium`/`N/A`).
- `V8` (`Mentah`), `V9` (`SetengahMatang`), `V3` (`Matang`) langsung dari `SortingCountersSnapshot`.
- `V7` (`SystemStatus`: `READY`, `MEASURING`, `SORTING`, `HOLD`, `FAULT`, `UNINIT`) & `V14` (`SystemReadyIndicator`: `1` hanya jika `localGates.allowsAutoSorting() && !remotePaused && state == Idle`, selain itu `0`).
- `V10` (`ServoStatus`): eksplisit berawalan `CMD` (posisi yang diperintahkan, bukan posisi fisik terukur; target bin `->W1/W2/W3`, bukan konfirmasi landing fisik; `S2:NA` bila sudut tidak tersedia).
- `V11` (`EventLog` Terminal): format deterministik ringkas **maksimal 116 byte** (aman di dalam `BLYNK_MAX_SENDBYTES=128`), memuat `#cycleId`, timestamp WIB atau `UP:<ms>ms`, disposisi (`OK`/`REJ`/`FLT`), kategori/grade, diameter/RGB (atau `NA`), `S2` commanded, dan `EX:1/0` (confirmed chamber exit). `V11` dikirim **paling akhir** dalam batch agar kegagalan tengah batch tidak menduplikasi baris log Terminal.

### D. Single Outcome Ownership & Kontrak Handover Stage 15
- `CloudClient` **tidak pernah** memanggil `OrangeSorter::takeOutcome()`.
- Konsumsi terkoordinasi lewat `observePipeline(pipeline, netTime, liveStatus)` atau `submitCycleEvent(stampedEvent, counters, liveStatus)` menggunakan `SortingOutcomePipeline::displayView()` + `NetworkTimeService::stampEventRecord()`.
- Slot per-fruit event (`pendingEvent_`) terpisah dari slot latest-state telemetry (`latestStatus_` + `latestCounters_`).
- Event baru saat `pendingEvent_` masih terisi **tidak pernah** menimpa event pending secara diam-diam: mengembalikan `CloudError::PendingEventBusy` dan menaikkan `pendingBusyRejectCount_` (menyediakan kontrak handover eksplisit `hasPendingEvent()` / `takePendingEventForStage15Handover()` untuk ring buffer Stage 15).
- Duplicate/out-of-order `cycleId` ditolak (`CloudError::DuplicateEvent`).
- Saat reconnect: men-schedule sinkronisasi latest status + counters (`V7`, `V14`, `V8`, `V9`, `V3`) dan melanjutkan sisa batch pending dari `batchCursor_` secara rate-limited tanpa duplikasi `V11`.
- **Batas delivery sebelum Stage 15 dicatat jujur:** hanya 1 slot per-fruit event pending dalam RAM; bila >1 buah selesai selama cloud putus sebelum Stage 15, event berikutnya membutuhkan ring buffer Stage 15 agar tidak tertahan/terlewat.

### E. Keamanan Remote Auto Mode (`V4`)
- Memisahkan `remotePaused_` dari `LocalSafetyGates` (`productionArmed`, `timingGateClosed`, `calibrationReady`, `modelReady`, `hardwareFaultActive`, `rehomeAuthorized`, `gatePathClear`, `downstreamClear`, `staleCycleActive`, `localStopRequested`).
- `V4 == 0` (Pause/Stop) selalu dihormati pada sesi terautentikasi (fail-safe) → `SorterPermission{enabled=false, stop=true}`.
- `V4 == 1` (Resume/Auto-Enable) **ditolak** bila: `retained == true` (stale retained command pasca reconnect!), `!blynkConnected`, salah `sessionId`, `commandSeq` mundur/duplikat, atau **salah satu** gerbang lokal tidak terpenuhi (`DisarmedProduction`, `TimingGateOpen`, `CalibrationNotReady`, `ModelNotReady`, `HardwareFaultActive`, `RehomeNotAuthorized`, `ClearanceNotConfirmed`, `LocalGateBlocked`).
- `computeSorterPermission(gates)` **tidak pernah** memalsukan `rehome`, `gatePathClear`, atau `downstreamClear`, dan **tidak pernah** menyentuh aktuator. Pada firmware produksi `DISARMED` (`productionArmed == false`), `enabled` selalu `false`. Saat cloud offline dan tidak ada remote pause eksplisit, sortir lokal tetap berjalan jika seluruh gerbang lokal terpenuhi.

---

## 4. Matriks Pengujian & Mutasi Terarah (`STD-TEST-01`–`08`)

- **Baseline:** 251 native & ASan/UBSan tests.
- **Suite Baru `test_cloud_client`:**
  - Validasi konfigurasi, placeholder, owned string anti-DSE + ASan stack frame, budget Option A `> 4,000 µs`.
  - Lifecycle koneksi Blynk: `WaitingForWifi`, `Connecting`, timeout + `abortConnect`, `InvalidToken` (`AuthFailed`), `ConnectFailed`, bounded exponential backoff, stale `attemptId`, disconnect & reconnect sync, `reset()` / re-entrant `begin()` teardown.
  - Independent `V0–V14` mapping oracle: seluruh 9 kombinasi `(Maturity × Size)`, absent RGB/size (never zero!), NaN/Inf/out-of-range diameter, `mm → cm` conversion, Fault sebelum & setelah exit, Rejected outcome, `V10` commanded-only semantics, `V11 <= 116 B` compact format, `SortingCountersSnapshot` consistency (0 recomputation).
  - Rate limiting (`minWriteIntervalMs`, `maxWritesPerTick`), mid-batch disconnect & partial write failure retry tanpa duplikasi `V11`, `submitted != confirmed delivery`, anti-overwrite pending event (`PendingEventBusy`) & Stage 15 handover, duplicate/reordered `cycleId`.
  - Remote `V4` safety matrix: retained `V4=1` pasca reconnect ditolak, stale session/seq, invalid pin/value, setiap 1 dari 10 gerbang lokal gagal menolak `V4=1` dengan alasan spesifik, `V4=0` pause fail-safe, disarmed production selalu `enabled=false`.
  - Monotonic `uint32_t` rollover & 1 ms clock regression, timing overrun `> 4,000 µs` skipping writes.
  - Exhaustive small-domain Cartesian transition matrix + 2.000-step fixed-seed randomized fault-injection (`seed 0xEC010014`) terhadap independent `ReferenceBlynkOracle`.
  - Integrasi penuh bersama `OrangeSorter` Stage 10B + `SortingEventLogger` Stage 11 + `SortingOutcomePipeline` Stage 12 + `NetworkTimeService` Stage 13 (online, mid-cycle disconnect, offline sorting tak terganggu, reconnect resync, remote `V4=0` pause & safe `V4=1` resume, 0 competing `takeOutcome()`).
- **Mutasi Terarah (≥ 25 mutasi non-ekuivalen):** salah Virtual Pin (`V0..V14`), salah satuan `mm/cm`, salah kategori/grade, counter salah sumber, invalid/absent measurement dikirim sebagai `0`, rate guard dihapus, `wifiConnected` dianggap `blynkConnected`, submission dianggap confirmed delivery, duplicate event publication, pending event tertimpa, stale/retained `V4=1` diterima, remote enable melewati readiness/disarmed/fault/clearance, blocking transport overrun diabaikan, teardown transport hilang, pointer kredensial dangkal.
