# Orange Sorter — Deployment Readiness & Operator Guide (`STD-DEPLOY-01` & `STD-DIAG-01`)

- **Tanggal penyusunan:** `2026-12-14` (WIB)
- **Baseline:** `Doni-15/orange-sorter` · Branch `master` · HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2` · Hardware `REV D-S v1.2 EC-01` · BOM `19/19` terkunci
- **Status Firmware:** Komposisi software lengkap (`Stage 1–16` + `Alt-B3/B2` + `Alt-O1` + `STD-DIAG-01`), **boot default `DISARMED`**, **Production Timing Gate `OPEN`**, **Kalibrasi Fisik `PENDING` (`Stage 5B`)**, **Model RF Aktual `PENDING` (`Stage 8B`)**.
- **Integritas Bukti:** Dokumen ini **tidak mengandung** nilai kalibrasi fabrikasi, model RF fiktif, screenshot dashboard Blynk palsu, maupun klaim lulus fisik/akademik. Seluruh eksekusi flashing, bench, dan arming fisik tetap menunggu persetujuan eksplisit Doni.

---

## 1. Reproducible Firmware Builds & Manifest Biner

Seluruh target dikompilasi dari satu sumber kebenaran `code_hardware/` dengan dependency terkunci pada [`code_hardware/platformio.ini`](../../../code_hardware/platformio.ini) (`espressif32@8.0.0`, `Adafruit TCS34725@1.4.4`, `Adafruit BusIO@1.17.4`, `Adafruit SSD1306@2.5.18`, `Adafruit GFX Library@2.0.0`, `ESP32Servo@6.0.0`, `Blynk@1.4.0`):

| Environment PlatformIO | Peran & Cakupan | Isolasi Keselamatan | Perintah Build Reproducible |
|---|---|---|---|
| `esp32doit-devkit-v1` *(default)* | Firmware produksi terintegrasi penuh (`Stage 1–16` + Core-0 `Esp32NetworkWorker` + `Alt-O1` OLED) | Boot **`DISARMED`**, `S1`/`S2` pin `INPUT`, **`0` simbol `HardwareDiagnostics` / manual servo** dalam `firmware.elf` | `pio run -d code_hardware -e esp32doit-devkit-v1` |
| `hardware_diagnostics` | Firmware commissioning & diagnostik interaktif Serial (`STD-DIAG-01`, menu `00`–`18` & `12S`) | Nol gerak servo saat boot, nol raw PWM bypass, auto-sort `DISARMED`, memakai driver & adapter produksi aktual | `pio run -d code_hardware -e hardware_diagnostics` |
| `timing_14_blynk` | Fixture terisolasi verifikasi kompilasi vendor `blynkkk/Blynk@1.4.0` + histogram latensi WiFi/NTP/Blynk | Nol servo, nol sensor, menolak kredensial placeholder fail-closed | `pio run -d code_hardware -e timing_14_blynk` |
| `timing_10a` | Fixture terisolasi pengukuran latensi Option A akuisisi kooperatif `TCS34725` + `HC-SR04` | Nol servo; lihat prosedur [`008-10a-fixture-procedure.md`](../../011-stage-10-sorting-fsm/10a/final/008-10a-fixture-procedure.md) | `pio run -d code_hardware -e timing_10a` |
| `smoke_01_esp32` .. `smoke_08_integrated` | Smoke test per-subsistem & mode kalibrasi horn-terlepas `smoke_06`/`smoke_07` | Terpisah dari production ELF | `pio run -d code_hardware -e <env>` |

SHA-256 biner hasil build final pasca-remediasi (`firmware.elf` dan `firmware.bin` untuk `esp32doit-devkit-v1`, `hardware_diagnostics`, dan `timing_14_blynk`) tercatat pada [`evidence/18r3-binaries.sha256`](evidence/18r3-binaries.sha256) dan diverifikasi terhadap manifest source [`evidence/18r3-source.sha256`](evidence/18r3-source.sha256) *(arsip historis Pass 1 [`18-*.sha256`](../evidence/18-evidence.sha256) dan Pass 2 [`18r2-*.sha256`](../evidence/18r2-evidence.sha256) dipertahankan utuh tanpa ditimpa)*.

---

## 2. Konfigurasi Kredensial (`Secrets.hpp.example`, `G12`)

1. Salin [`code_hardware/include/config/Secrets.hpp.example`](../../../code_hardware/include/config/Secrets.hpp.example) menjadi `code_hardware/include/config/Secrets.hpp` **secara lokal saja** (sudah tercatat pada `.gitignore`).
2. Ganti seluruh string placeholder (`TMPL_REPLACE_ME`, `REPLACE_WITH_BLYNK_AUTH_TOKEN`, `REPLACE_WITH_WIFI_SSID`, `REPLACE_WITH_WIFI_PASSWORD`) dengan kredensial lokal Anda. Untuk simulasi Wokwi, gunakan `SSID="Wokwi-GUEST"` dan `Password=""`.
3. **Aturan Fail-Closed:** Apabila `Secrets.hpp` belum dibuat atau masih mengandung substring `REPLACE_ME` / `REPLACE_WITH_`, firmware tetap terkompilasi bersih namun menolak koneksi WiFi/Blynk secara fail-closed; penyortiran lokal tetap dapat berjalan independen tanpa jaringan.
4. **Larangan Mutlak:** Jangan pernah melakukan `git add`, menyimpan di `artifact/`, mencetak di Serial log, atau memasukkan `Secrets.hpp` ke dalam ZIP tugas PAS. Skrip [`export_arduino_ino.py`](../../../code_hardware/scripts/export_arduino_ino.py) dan [`check_xtensa_integrity.py`](../../../code_hardware/scripts/check_xtensa_integrity.py) memblokir kebocoran `Secrets.hpp` secara otomatis.

---

## 3. Electrical Preflight Checklist (Wajib Sebelum Power-On / Flash)

Referensi wiring fisik & diagram terkunci: [`005-wokwi-assembly-reference/final/wiring-guide.md`](../../005-wokwi-assembly-reference/final/wiring-guide.md) dan [`code_hardware/docs/04-wiring.md`](../../../code_hardware/docs/04-wiring.md).

- [ ] **Pemisahan Rail Daya:** Rail A (USB-C / `5 V` ESP32 + `3.3 V` `TCS34725` & optional `SSD1306`) terpisah dari Rail B (PSU eksternal `5 V >= 2 A` khusus `S1 SG90`, `S2 MG996R`, dan `HC-SR04 VCC`). Tidak ada servo yang mengambil daya dari pin `3V3` atau `VIN` USB laptop.
- [ ] **Star Ground:** Titik `GND` Rail A, `GND` Rail B, `GND` ESP32, `GND` sensor, dan `GND` kedua servo terhubung ke satu simpul referensi bersama (`Star GND`).
- [ ] **Level Divider `HC-SR04 ECHO` (`5 V -> 3.125 V`):** Resistor seri `1.2 kΩ` (dari `ECHO` ke node `GPIO 18`) dan `2.0 kΩ` (dari node `GPIO 18` ke `GND`) terpasang benar. Uji kontinuitas & rasio pembagi dengan multimeter **sebelum** kabel sinyal dihubungkan ke `GPIO 18`.
- [ ] **Verifikasi Pin GPIO Terkunci (`Pins.hpp`):**
  - `GPIO 21` = I²C `SDA`, `GPIO 22` = I²C `SCL` (bus tunggal `STD-I2C-01`, `100 kHz`, `TCS34725 0x29` + optional `SSD1306 0x3C`)
  - `GPIO 5` = `HC-SR04 TRIG` (output rendah saat boot), `GPIO 18` = `HC-SR04 ECHO` (lewat divider `1.2 kΩ / 2.0 kΩ`)
  - `GPIO 23` = `S1 SG90` PWM, `GPIO 19` = `S2 MG996R` PWM (keduanya dipegang `INPUT` saat boot `DISARMED`)
- [ ] **Aturan Horn Servo Dilepas:** Sebelum kalibrasi endpoint `S1`/`S2` selesai, **lepas horn/lengan mekanis** dari poros kedua servo agar tidak membentur stopper PVC 4" bila arah atau batas PWM belum dikalibrasi.
- [ ] **Stabilitas Tegangan Beban:** Siapkan multimeter untuk memverifikasi `V_load >= 4.75 V` pada Rail B saat servo bergerak (jika turun `< 4.75 V`, hentikan uji dan perbaiki suplai/kabel).

---

## 4. Urutan Flashing & Bring-Up Bertahap

> [!CAUTION]
> **Jangan** melakukan `pio run -t upload` tanpa izin eksplisit Doni dan tanpa menyelesaikan seluruh item §3 Electrical Preflight Checklist.

1. **Langkah 1 — Interactive Hardware Diagnostics (`[env:hardware_diagnostics]`):**
   ```bash
   pio run -d code_hardware -t upload -e hardware_diagnostics --upload-port /dev/ttyUSB0
   pio device monitor -d code_hardware -b 115200
   ```
   Jalankan pengujian berurutan lewat terminal Serial (`115200 bps`, akhiri baris dengan `Enter`/LF) tanpa mengubah kode:
   - `17` (Boot & I²C Bus Self-Check — verifikasi `0x29` terdeteksi, `0x3C` terdeteksi bila OLED terpasang, heap sehat, `DISARMED=1` ter-latch sejak boot)
   - `06` (`TCS34725` raw RGBC + `10x` rata-rata) & `07` (`HC-SR04` raw distance) — pastikan sensor merespons tanpa `I2CDeviceNotFound`/`ColorSaturated`/`EchoTimeout`
   - `08` (`OLED` jika terpasang) — konfirmasi visual `Y/N/S` + verifikasi koeksistensi `TCS34725` pasca-render (jujur `FAIL` bila `TCS34725` absen/error, jujur `SKIPPED` bila OLED tidak terpasang)
   - `01` (Servo `S1` Gate — **horn dilepas dulu**, selesaikan **3 langkah** checklist pra-gerak `1/3 Electrical`, `2/3 ClearPath`, `3/3 EndpointReady`, verifikasi `S1` kembali ke commanded `Closed`, lalu konfirmasi `Y/N/S`; konfirmasi `Y` pada `01` **wajib** sebelum `02`–`05` diizinkan)
   - `02`–`05` (Servo `S2` `W1`/`W2`/`W3`/Standby — **terkunci interlock** sampai `S1` berstatus `gateReady && Closed && !moving` **dan** terkonfirmasi operator lewat `01`; setiap fault, abort `00`, perubahan posisi, atau reset otomatis membatalkan konfirmasi `S1`)
   - `09` (`WiFi`), `10` (`NTP`), `11` (`Blynk` — sesi cloud **tidak diinisialisasi** sebelum operator mengonfirmasi `Y` bahwa target adalah **test device terisolasi**, lalu `PollingBlynk` menghubungkan TLS & mengirim probe pin ke Core 0 sebelum meminta verdict dashboard `Y/N/S`)
   - `12` (harus jujur `BLOCKED` `ModelNotReady` sebelum Stage 8B) & `12S` (uji deterministik software synthetic)
   - `13` (Logger/Counter terisolasi), `14` (Offline Queue/Replay terisolasi), `18` (Safe Fault & Containment)
   - `16` (Cetak tabel ringkasan sesi + salin blok CSV 9-kolom di antara penanda `BEGIN_DIAG_CSV` dan `END_DIAG_CSV` ke file `.csv` di laptop sebagai log commissioning sesi).
2. **Langkah 2 — Kualifikasi Timing Empiris (`[env:timing_10a]` & `[env:timing_14_blynk]`):**
   - Flash `[env:timing_10a]` dan jalankan prosedur [`008-10a-fixture-procedure.md`](../../011-stage-10-sorting-fsm/10a/final/008-10a-fixture-procedure.md) untuk memvalidasi Option A jalur akuisisi (`<= 4.000 us` sehat, `<= 8.000 us` fault cleanup, stop `<= 18.000 us`).
   - Flash `[env:timing_14_blynk]` pada **test device Blynk terisolasi**; jalankan perintah Serial `w` (WiFi), `n` (NTP), `c` (Blynk connect), `r` (`100x Blynk.run()`), `v` (`15x virtualWrite` rate-limited), `h` (heap & stack HWM), `d` (disconnect) serta checklist §8 di bawah.
3. **Langkah 3 — Kalibrasi Fisik (`Stage 5B`, `STD-CAL-01`):**
   - Ikuti penuh [`006-stage-05-calibration/final/empirical-protocol.md`](../../006-stage-05-calibration/final/empirical-protocol.md) dan 5 template CSV di [`006-stage-05-calibration/final/templates/`](../../006-stage-05-calibration/final/templates/):
     - Referensi hitam/putih `TCS34725` + `>= 9` jeruk uji warna (rata-rata `10x` pembacaan).
     - Kalibrasi geometri `EC-01` (`alpha` & `d0` aktual) + `>= 9` jeruk uji ukuran dibandingkan jangka sorong (mencatat `R, G, B, diameter_mm, diameter_caliper_mm`).
     - Kalibrasi endpoint mekanis `S1` & `S2` (awal memakai `smoke_06`/`smoke_07` horn terlepas, kemudian verifikasi berbeban) serta pengukuran empiris `gateClearanceMs`, `closedAllowanceMs`, `downstreamClearanceMs`, dan window deteksi jam.
   - Hanya setelah seluruh nilai diukur nyata, ganti profil `CalibrationOrigin::Provisional` menjadi `CalibrationOrigin::Physical` ber-provenance (termasuk promosi validasi `FruitPresenceTracker::validConfiguration()` dari `Synthetic` ke `Physical` bersamaan dengan profil kalibrasi fisik Stage 5B).
4. **Langkah 4 — Integrasi Model Random Forest Aktual (`Stage 8B`):**
   - Ikuti kontrak handoff tim AI pada [`code_hardware/docs/07-model-integration.md`](../../../code_hardware/docs/07-model-integration.md) dan [`009-stage-08-classification/final/ai-team-handoff.md`](../../009-stage-08-classification/final/ai-team-handoff.md):
     - Terima `RfModel.hpp` zero-heap hasil training offline di luar ESP32 beserta `5–10` golden vectors dan metadata versi model/dataset (zero data leakage).
     - Buktikan `100%` prediction parity di `pio test -e native` sebelum mengganti status `RandomForestClassifier::isReady()` dari `false` (`ModelNotReady`).
     - Dokumentasikan analisis minimal `1` kasus salah klasifikasi sesuai Soal Tahap 2.
5. **Langkah 5 — Firmware Produksi (`[env:esp32doit-devkit-v1]`):**
   - Flash `[env:esp32doit-devkit-v1]`. Firmware akan boot dalam kondisi **`DISARMED`** hingga `productionTimingGateClosed`, `physicalCalibrationVerified`, `actualModelReady`, dan otorisasi arming lokal eksplisit terpenuhi bersamaan.

---

## 5. Panduan Serial Diagnostics (`STD-DIAG-01`) & Troubleshooting

### A. Prosedur Singkat Terminal Serial (`115200 bps`, baris diakhiri LF/CR)

1. Buka monitor Serial (`pio device monitor -d code_hardware -b 115200` atau Arduino Serial Monitor `115200 baud`, `Newline`).
2. Setelah boot, menu `00`–`18` & `12S` tampil otomatis (`AUTO-SORTING: DISARMED`, nol gerak aktuator). Ketik `?` atau `MENU` kapan saja untuk menampilkan ulang daftar menu.
3. Ketik kode dua digit (mis. `17`, `06`, `01`, `12S`, `16`) lalu tekan `Enter`.
4. Untuk tes fisik servo (`01`–`05`), jawab 3 prompt keselamatan (`[SAFETY 1/3]` Electrical, `[SAFETY 2/3]` ClearPath, `[SAFETY 3/3]` EndpointReady) dengan `Y`/`N` (atau `00` untuk Abort segera), lalu setelah ramp selesai berikan pengamatan fisik aktual dengan `Y` (Pass), `N` (Fail), atau `S` (Skip).
5. Ketik `00` atau `ABORT` kapan saja saat tes aktif (termasuk saat ramp servo, polling jaringan, atau Menu `15`) untuk membekukan ramp aktif secara aman via `holdCommand()` (`FaultSupervisor::evaluateStateContainment()`, nol unconditional detach / blind close).
6. Ketik `16` untuk mencetak ringkasan status (`PASS/FAIL/BLOCKED/SKIPPED/ABORTED/RUNNING/NOT_RUN`) dan blok CSV 9-kolom di antara `BEGIN_DIAG_CSV` dan `END_DIAG_CSV`; salin blok tersebut ke file `.csv` di laptop. Setiap tes dapat diulang secara individual kapan saja tanpa menyunting kode.

### B. Ringkasan Menu Interaktif (`00`–`18` & `12S`)

| Kode | Tes / Aksi | Domain Verifikasi | Aturan Verdict Jujur |
|---|---|---|---|
| `00` / `ABORT` | Immediate Safe Containment | `SoftwareCheck` | Preempt kapan saja; panggil `FaultSupervisor::evaluateStateContainment()` + `applyDiagnosticActuatorContainment()` (`holdCommand()` pada ramp aktif; nol unconditional detach / blind close; membatalkan konfirmasi `S1`). |
| `01` | S1 Gate Open / Close | `OperatorConfirmed` | Wajib **3 langkah** pra-gerak (`1/3 Electrical`, `2/3 ClearPath`, `3/3 EndpointReady`) → ramp produksi `S1` (open → settle → close) → verifikasi kembali `Closed` → verdict operator `Y/N/S`. Konfirmasi `Y` membuka prasyarat `S1` untuk `02`–`05`. |
| `02`–`05` | S2 `W1` / `W2` / `W3` / Standby | `OperatorConfirmed` | **Terkunci interlock fail-closed** kecuali `gateReady && gateState == Closed && !gateMoving` **dan** `01` sudah dikonfirmasi `Y` oleh operator (nol gerak otomatis S1); wajib 3 langkah pra-gerak → ramp `S2` → verdict `Y/N/S`. |
| `06` | `TCS34725` RGBC (`10x` avg) | `MeasuredHardware` | Memeriksa `readRaw()` **dan** error `readAveraged(10)`; tanpa kalibrasi fisik (`CalibrationOrigin::Physical`) hanya melaporkan `RAW_ONLY_UNCALIBRATED` (tidak pernah klaim akurasi terkalibrasi). |
| `07` | `HC-SR04` Distance / Diameter | `MeasuredHardware` | Tanpa kalibrasi fisik hanya melaporkan jarak mentah `RAW_ONLY_UNCALIBRATED` (bukan `PASS` akurasi EC-01). |
| `08` | `OLED SSD1306` (`0x3C`) | `OperatorConfirmed` | Jika tidak terpasang (MVP deferred) → `SKIPPED`; jika terdeteksi → render frame uji + cek koeksistensi nyata `TCS34725` (`FAIL` bila `TCS34725` gagal) + `Y/N/S`. |
| `09` | WiFi Connectivity | `MeasuredHardware` | Cek SSID/password valid & IP non-zero non-blocking pada Core-0 worker; placeholder/kosong → `BLOCKED`; **0 inisialisasi atau lalu lintas Blynk**. |
| `10` | NTP Time Sync | `MeasuredHardware` | Membedakan `wifiConnected` vs `ntpSynchronized` (wajib `SNTP_SYNC_STATUS_COMPLETED` sesi aktif, kebal RTC hangat); gagal → `FAIL`/`BLOCKED` dengan uptime fallback jujur. |
| `11` | Blynk Cloud (Isolated Test Device) | `CloudDashboardConfirmation` | Sesi `CloudClient` baru diinisialisasi **setelah** operator menjawab `Y` bahwa target adalah test device terisolasi → `PollingBlynk` menghubungkan TLS & mengirim probe pin ke Core-0 → wajib verdict dashboard `Y/N/S`. |
| `12` | AI Production Classification | `SoftwareCheck` | Tanpa model RF aktual → wajib **`BLOCKED`** (`ModelNotReady`). |
| `12S` | AI Synthetic Software Fixture | `SoftwareCheck` | Uji deterministik pipeline 9 kombinasi + `Unknown` dengan label eksplisit `SYNTHETIC_SOFTWARE_ONLY` (bukan pass produksi). |
| `13` | Logger & Counter (Isolated) | `SoftwareCheck` | Verifikasi CSV 24-kolom & counter pada instance lokal diagnostik (nol sentuhan ke state produksi). |
| `14` | Offline Queue & Replay (Isolated) | `SoftwareCheck` | Verifikasi FIFO 64-slot, `RejectNewest` overflow accounting, & preservasi timestamp pada instance lokal diagnostik. |
| `15` | Controlled Integrated Cycle | `OperatorConfirmed` | Memeriksa **seluruh** readiness gate (`Timing`, `Calibration`, `Model`, `Sensor`, `Actuator`); otomatis **`BLOCKED`** bila ada gate terbuka; eksekusi non-blocking sehingga `00` Abort aktif setiap tick. |
| `16` | Diagnostic Summary & CSV Export | `SoftwareCheck` | Cetak tabel status (`NOT_RUN`, `RUNNING`, `PASS`, `FAIL`, `SKIPPED`, `BLOCKED`, `ABORTED`) + CSV 9-kolom RFC-4180 (`BEGIN_DIAG_CSV`..`END_DIAG_CSV`). |
| `17` | Boot & Bus Self-Check | `MeasuredHardware` | Pasif read-only (0 gerak aktuator): scan I²C `0x29`/`0x3C`, cek heap, verifikasi status `DISARMED` yang di-latch saat boot (tetap akurat pasca uji `01`–`05`). |
| `18` | Safe Fault & Containment Check | `SoftwareCheck` | Verifikasi `evaluateStateContainment()` & penolakan bypass remote `V4=1`. |

### C. Tabel Troubleshooting Berdasarkan `Failure Reason` Aktual (`HardwareDiagnostics.cpp`)

| `Failure Reason` | Penyebab Umum | Tindakan Perbaikan Operator |
|---|---|---|
| `InterlockS1NotClosed` | Meminta uji `S2` (`02`–`05`) saat `S1` bukan `gateReady && Closed && !moving` atau belum dikonfirmasi `Y` lewat Menu `01` (atau ter-invalidasi oleh fault/abort/reset) | Jalankan Menu `01` hingga `S1` kembali `Closed` & dikonfirmasi `Y` oleh operator sebelum menguji `02`–`05`. |
| `InterlockSimultaneousMotion` | Meminta gerak servo saat aktuator lain sedang bergerak | Tunggu ramp aktif selesai atau jalankan `00` Abort untuk membekukan ramp secara aman. |
| `ConfirmationTimeout` | Operator tidak menjawab prompt dalam 30 detik | Pastikan ruang aman lalu ulangi kode menu (individual retest aman kapan saja). |
| `OperatorAbortCommand` / `OperatorObservedMismatch` | Operator menekan `00`/`ABORT` atau `N` saat verifikasi fisik/dashboard | Periksa mekanik/wiring (horn, suplai 5 V Rail B `>= 4.75 V`, arah putar, tampilan OLED/Blynk) sebelum retest. |
| `ActuatorFault` / `ActuatorCommandFailed` | Servo masuk `Fault` / kehilangan readiness di tengah gerak atau gagal inisialisasi/perintah | Putus beban bila perlu, periksa suplai 5 V Rail B, Star GND, pin `GPIO 23` (`S1`) & `GPIO 19` (`S2`), lalu retest `01`. |
| `I2CDeviceNotFound` / `ColorSaturated` / `ColorReadFailed` | `TCS34725` (`0x29`) gagal inisialisasi, saturasi cahaya, atau gagal baca `readRaw`/`readAveraged(10)` | Periksa pin `SDA=21/SCL=22`, suplai 3.3 V, Star GND, serta pencahayaan ruang uji via menu `17` & `06`. |
| `EchoTimeout` / `SizeReadFailed` | `HC-SR04` (`TRIG=5`, `ECHO=18`) timeout atau gagal baca jarak | Periksa suplai 5 V Rail B, kabel `TRIG=GPIO 5`, dan level divider `1.2 kΩ / 2.0 kΩ` pada `ECHO=GPIO 18`. |
| `OledDeferredOrNotPresent` / `OledOrI2cFailure` | Modul OLED `0x3C` tidak terpasang (normal untuk MVP → `SKIPPED`) atau gagal render / gagal koeksistensi `TCS34725` | Untuk MVP tanpa OLED, `SKIPPED` valid; jika OLED terpasang, cek alamat `0x3C`, `3.3 V`, dan pembacaan `TCS34725` `0x29`. |
| `ModelNotReady` | `RandomForestClassifier` produksi masih terkunci menunggu Stage 8B | Lakukan handoff model RF aktual (`docs/07-model-integration.md`); gunakan `12S` hanya untuk uji software synthetic. |
| `TimingGateOpen` / `CalibrationUnverified` | Gate `10C` atau kalibrasi fisik `Stage 5B` belum selesai | Selesaikan `timing_10a`, `timing_14_blynk`, dan bench `Stage 5B` sebelum mencoba `15` atau arming produksi. |
| `MissingOrPlaceholderCredentials` | `Secrets.hpp` belum dibuat atau masih berisi `REPLACE_ME` / `REPLACE_WITH_*` | Salin `Secrets.hpp.example` ke `Secrets.hpp` lokal dengan kredensial WiFi & isolated test device Blynk. |
| `WifiNotConnected` / `WifiConnectTimeout` / `NtpTimeout` | AP 2.4 GHz belum tersambung, timeout koneksi, atau UDP 123 NTP tidak mencapai `SNTP_SYNC_STATUS_COMPLETED` | Jalankan `09` dulu, cek AP 2.4 GHz (ESP32 tidak mendukung 5 GHz) dan akses internet/UDP 123 sebelum `10`/`11`. |
| `BlynkAuthFailed` / `BlynkNotConnectedOrFailed` | Token test device Blynk ditolak (`TOKEN_INVALID`), TLS handshake/CA gagal, atau probe timeout | Periksa `BLYNK_TEMPLATE_ID` & `BLYNK_AUTH_TOKEN` test device terisolasi serta konektivitas HTTPS/TLS port 443. |

---

## 6. Panduan Dashboard Blynk (`V0–V14`)

Konfigurasi lengkap Template, Device, Datastream `V0–V14`, tipe data, satuan, rentang, serta pemetaan widget (`Value Display`, `Gauge`, `LED`, `SuperChart`, `Terminal`, dan tombol `Auto Mode V4`) tersedia pada panduan resmi yang telah diterima:
- [`artifact/015-stage-14-blynk/final/002-dashboard-configuration-guide.md`](../../015-stage-14-blynk/final/002-dashboard-configuration-guide.md)
- Referensi kontrak kode: [`code_hardware/include/config/BlynkConfig.hpp`](../../../code_hardware/include/config/BlynkConfig.hpp) dan [`code_hardware/docs/08-blynk.md`](../../../code_hardware/docs/08-blynk.md)

**Catatan Penting:**
- Dashboard live belum dibuat secara otomatis dan tidak ada screenshot fabrikasi.
- Gunakan **Blynk Test Device terisolasi** selama `timing_14_blynk` dan `hardware_diagnostics` menu `11` agar counter dan SuperChart produksi tidak terkontaminasi.
- Pengiriman lokal `Blynk.virtualWrite()` dicatat sebagai **`LocallySubmitted` (`deliveryUnknown`)**, bukan bukti penyimpanan cloud sebelum operator memverifikasi nilai pada dashboard.

---

## 7. Operator Recovery Guide (`FaultSupervisor` — Stage 16)

1. **Prinsip Keselamatan Inti:**
   - Software stop (`V4=0` atau local stop) **bukan** emergency hardware stop; untuk bahaya fisik segera putus suplai daya Rail B.
   - Firmware **tidak pernah** melakukan automatic repeated servo cycling untuk mencoba membebaskan jeruk macet, dan **tidak pernah** menjalankan unconditional detach universal terhadap kedua servo.
   - Aksi containment mengikuti fase FSM (`FaultSupervisor::evaluateStateContainment()`):
     - Di `Idle` / `Holding`: pertahankan `S1` tertutup (`HoldCurrentSafe`) dan `S2` diam.
     - Di `Measuring` / `ColorPhase`: hentikan akuisisi; cleanup I²C hanya berjalan jika `S1` masih tervalidasi menahan (`holdingSafe=true`).
     - Di `OpeningGate` / `Releasing` / `ClosingGate`: pertahankan posisi aman sesuai `GateState`, tunggu clearance aditif (`closedAllowanceMs + downstreamClearanceMs`) sebelum `S2` diizinkan bergerak kembali.
2. **Prosedur Pemulihan Operator (10 Prasyarat Lokal Wajib):**
   - Remote `V4=1` (Blynk Auto-Enable) **selalu ditolak** untuk menghapus fault atau melewati readiness.
   - Untuk pulih setelah `FAULT:*` / dugaan jam (`SuspectedObstruction`):
     1. Kosongkan ruang ukur dan saluran keluar secara manual (bila perlu matikan Rail B dulu).
     2. Verifikasi tidak ada buah tertinggal di bawah `HC-SR04`, tidak ada kabel longgar, dan tegangan Rail B `>= 4.75 V`.
     3. Berikan otorisasi pemulihan **lokal** (`localOperatorAuthorized=true`) hanya ketika seluruh 10 gate terpenuhi: fault aktif teridentifikasi & penyebab hilang, sensor siap, aktuator siap, kalibrasi valid, model siap, gate & downstream clearance terpenuhi, timing valid, tidak ada stop aktif, dan sesi rehome diotorisasi lokal.
     4. Setelah reset/reboot, sistem **selalu kembali ke `DISARMED`** dan tidak pernah melanjutkan siklus lama (`stale cycle`).

---

## 8. Empirical Verification Checklist (Target ESP32 Nyata — Status: `PENDING_PHYSICAL_VALIDATION`)

Seluruh bukti di bawah **belum dijalankan di hardware fisik** dan wajib dieksekusi setelah hardware & izin bench tersedia (menggabungkan [`014/002-empirical-protocol.md`](../../014-stage-13-wifi-ntp/final/002-empirical-protocol.md), [`015/003-empirical-protocol.md`](../../015-stage-14-blynk/final/003-empirical-protocol.md), [`016/002-empirical-protocol.md`](../../016-stage-15-offline-queue/final/002-empirical-protocol.md), [`017/002-empirical-protocol.md`](../../017-stage-16-failure-jam/final/002-empirical-protocol.md), dan persyaratan Core-0 / `Alt-O1`):

- [ ] **EC-01 & Warna (`Stage 5B`):** `>= 9` jeruk warna + `>= 9` jeruk ukuran vs jangka sorong + verifikasi `V_load >= 4.75 V`.
- [ ] **Option A Core-1 Acquisition (`timing_10a`):** Healthy tick `<= 4.000 us`, healthy gap `<= 5.000 us`, authorized fault tick `<= 8.000 us`, authorized fault gap `<= 10.000 us`, local stop `<= 18.000 us`, publication `< 2.500 ms`, ultrasonic ping interval `>= 61.000 us`.
- [ ] **Core-0 Network Worker & `timing_14_blynk`:**
  - [ ] Reconnect storm (matikan/nyalakan AP WiFi 5× berturut-turut): ukur Core-1 max tick/gap (harus tetap `<= 4.000 / 5.000 us`), verifikasi zero WDT reset di Core 0 & Core 1.
  - [ ] DNS / TCP / TLS handshake & stall delays: uji AP tanpa internet (TLS-only adapter `useTls == true` dengan verifikasi CA + hostname, `NetworkClient::setConnectionTimeout(2000)` + `Stream::setTimeout(2000)` + `setHandshakeTimeout(2)` + batas outer `connectBounded(4500 ms)` dan `BLYNK_RUN_YIELD() = vTaskDelay(1)` terisolasi di Core 0, nol gangguan pada sorting lokal Core 1 dan nol deadlock startup terhadap UDP SNTP).
  - [ ] Network failure (`AT-05`): putus router selama `>= 10` siklus sortir → verifikasi `OfflineRecordQueue` menampung & menyinkronkan FIFO oldest-first saat pulih tanpa duplikasi counter/Serial log.
  - [ ] Remote `V4=0` pause preemption di bawah backlog replay penuh + penolakan retained `V4=1` saat reconnect (termasuk `BLYNK_WRITE(V4)` di tengah `connect()`).
- [ ] **OLED Incremental Refresh (`Alt-O1` `16 B` @ `100 kHz`, 1 Wire Tx / Slot) Coexistence:**
  - [ ] Ukur waktu aktual per slot pada `GPIO 21/22` — Slot A addressing (`8 B ≈ 0,72 ms`, `Wire.setTimeOut(2)`), Slot B data 16 B (`18 B ≈ 1,62 ms`, temporary `Wire.setTimeOut(3)` dengan RAII restore ke `2 ms`; cold init `Display::begin()` `50 ms`) — verifikasi seluruh slot `<= 4.000 us` Option A (nilai timeout bersifat provisional hingga validasi empiris!).
  - [ ] Verifikasi preemption seketika (termasuk mid-pair antara Slot A dan Slot B), restorasi timeout pada error/NACK, serta zero I²C error terhadap `TCS34725` (`0x29`) selama `>= 15` siklus berturut-turut.
- [ ] **Memory, Stack, Interrupt & Watchdog Audit (`>= 30` Siklus Kontinu):**
  - [ ] Catat `ESP.getFreeHeap()` awal & akhir serta `ESP.getMinFreeHeap()` (memisahkan heap runtime `WiFi`/`mbedTLS` dari modul aplikasi zero-heap).
  - [ ] Catat `uxTaskGetStackHighWaterMark()` untuk `loopTask` (Core 1) dan `os_net_c0` (Core 0, stack statis `6.144 B`).
  - [ ] Verifikasi zero interrupt starvation (`HC-SR04` ISR pada Core 1 vs WiFi ISR pada Core 0) dan zero Task Watchdog reset.
- [ ] **Academic Acceptance (`Stage 17` & `Stage 18`):**
  - [ ] `AT-04`: `15` jeruk berturut-turut dengan paritas 100% `Serial CSV == Counters == OLED == Blynk == fisik W1/W2/W3`.
  - [ ] `AT-06`: `30` jeruk unseen (`10` per kelas), Confusion Matrix `3x3` jujur (nol penghapusan gagal dari denominator), dan analisis `>= 3` sumber kesalahan.

---

## 9. Single-Source Arduino IDE `.ino` Export (`G16` — Soal Bagian E)

Repository **tidak menduplikasi** source firmware dalam bentuk folder `.ino` terpisah. Untuk menghasilkan bundel submission Arduino IDE dari single source of truth `code_hardware/`:

```bash
python3 -u -B code_hardware/scripts/export_arduino_ino.py \
  --output-dir /tmp/PAS_PenyortirJeruk_NamaKelompok_NIM \
  --sketch-name OrangeSorter
```

Jaminan otomatis skrip [`code_hardware/scripts/export_arduino_ino.py`](../../../code_hardware/scripts/export_arduino_ino.py) (teruji **7/7** unit test di [`test_export_arduino_ino.py`](../../../code_hardware/scripts/test_export_arduino_ino.py) standar & `-O`, serta terbukti lulus per-unit compile check `xtensa-esp32-elf-g++ -c` **28/28 unit, 0 error, 0 warning** hanya dengan `-I<sketch_dir>` pada [`evidence/18r3-ino-compile-check.txt`](evidence/18r3-ino-compile-check.txt); *catatan:* full Arduino IDE sketch preprocessing & linking melalui `arduino-cli compile` tetap merupakan langkah verifikasi di lingkungan host/Arduino IDE):
- Menghasilkan `<out>/OrangeSorter/OrangeSorter.ino` + `src/**` dengan seluruh `#include` & `__has_include` proyek ditulis ulang secara deterministik ke relative path valid Arduino IDE.
- Mengecualikan total `diagnostics/` (`STD-DIAG-01`) dan `Secrets.hpp` (menyertakan `src/config/Secrets.hpp.example`).
- Menghasilkan `LIBRARIES_REQUIRED.txt` (diparse langsung dari `code_hardware/platformio.ini`), `README_COMPILE.txt`, dan `EXPORT_SHA256SUMS.txt`.
- Menolak menulis ke dalam pohon `code_hardware/` agar repo bebas duplikasi.
- *Pertanyaan administratif tetap terbuka:* konfirmasi kepada Prof. Poltak Sihombing, Ph.D apakah folder PlatformIO lengkap + bundel `.ino` hasil ekspor ini diterima untuk penilaian UAS.

---

## 10. Disposition & Evidence Matrix Gap Inventory (`G01–G17`)

| Gap ID | Area Integrasi | Status Pasca Integrasi Software | Artefak / Source & Bukti Aktual | Sisa Gate Non-Software |
|---|---|---|---|---|
| **G01** | Full Application Composition (`src/main.cpp`) | `CLOSED_LOCALLY (DISARMED)` | [`ProductionApplication.{hpp,cpp}`](../../../code_hardware/include/application/ProductionApplication.hpp), [`src/main.cpp`](../../../code_hardware/src/main.cpp), `FaultSupervisor::disarm()` & `requestArm()` terikat ke `attemptRecovery()` (`I-01`), `test_full_integration` **4/4 PASS**, `INTEGRATED_PRODUCTION_ELF_COMPOSITION_OK (11/11)` | Arming menunggu `Stage 5B`, `Stage 8B`, `10C` |
| **G02** | Cooperative Acquisition Production Transport | `CLOSED_LOCALLY` | `Esp32EchoPort` ISR + `OrangeSorter(ProductionBindingTag, ...)` + `buildProductionSensors()` di `src/main.cpp`, build `esp32doit-devkit-v1` PASS (`0` warnings) | Uji empiris `timing_10a` di ESP32 fisik |
| **G03** | Actual ESP32 WiFi / NTP Adapter | `CLOSED_LOCALLY` | [`Esp32NetworkWorker.{hpp,cpp}`](../../../code_hardware/src/cloud/Esp32NetworkWorker.cpp) (`WiFi.setAutoReconnect(false)`, `configTime`, `SNTP_SYNC_STATUS_COMPLETED` session gate `I-08`), build `12/12` PASS | Uji empiris AP & NTP nyata (`E13-01`–`E13-04`) |
| **G04** | Actual Blynk Vendor-Header Compilation | `CLOSED_LOCALLY` | `<BlynkSimpleEsp32_SSL.h>` (`NO_GLOBAL_BLYNK`, `BLYNK_RUN_YIELD() = vTaskDelay(1)`) terkompilasi bersih di `timing_14_blynk`, `esp32doit-devkit-v1`, & `hardware_diagnostics` (`0` warnings) | Live Blynk server test |
| **G05** | Blynk Transport Adapter (`Alt-B3 + Alt-B2`) | `CLOSED_LOCALLY` | [`NetworkWorkerBridge.{hpp,cpp}`](../../../code_hardware/src/cloud/NetworkWorkerBridge.cpp) + [`Esp32NetworkWorker.cpp`](../../../code_hardware/src/cloud/Esp32NetworkWorker.cpp) (TLS-only `useTls==true`, `BoundedWiFiClientSecure` `setConnectionTimeout(2000)` + `setHandshakeTimeout(2)` + `connectBounded(4500 ms)` terverifikasi relokasi ELF `BOUNDED_TLS_SOCKET_TIMEOUT_RELOC_OK (2/2)`, `BLYNK_CONNECTED()` + `BlynkIncomingV4Tracker`), `test_network_worker` **11/11 PASS** | Uji empiris live Blynk + TLS heap/stack |
| **G06** | Isolated `[env:timing_14_blynk]` Fixture | `CLOSED_LOCALLY` | [`TimingHistogram.hpp`](../../../code_hardware/include/diagnostics/TimingHistogram.hpp) (**5/5 PASS**), [`timing_14_blynk.cpp`](../../../code_hardware/test/hardware/timing_14_blynk.cpp), build `SUCCESS` (`RAM 16.7% / 54,580 B`, `Flash 77.3% / 1,012,573 B`) | Eksekusi fisik di ESP32 |
| **G07** | Bounded Network Scheduling (Core-0 Static Worker) | `CLOSED_LOCALLY` | `SpscRingBuffer.hpp` + `NetworkWorkerBridge` (`0` `__atomic_*` helper Xtensa, `0` heap/exceptions, post-drain heartbeat refresh `I-03`, `workerGeneration_` V4 stamping `I-04`) + `xTaskCreateStaticPinnedToCore(..., core=0, 6144 B)`, Core-1 `isNetworkAllowedState()` | Uji empiris jitter & WDT pada ESP32 nyata |
| **G08** | Armed OLED Incremental Refresh (`Alt-O1`) | `CLOSED_LOCALLY` | [`Display.{hpp,cpp}`](../../../code_hardware/src/hardware/Display.cpp) (`16 B`/chunk @ `100 kHz`, strictly **1 Wire tx/slot**, RAII `Wire.setTimeOut(3)` -> `2 ms`, `frameSequence_` invalidation `I-05`) + `SortingOutcomePipeline::canStepIncrementalDisplay`, `test_oled_incremental` **7/7 PASS** (1,024 B GDDRAM oracle) | Pengukuran waktu slot nyata & koeksistensi `0x29`/`0x3C` |
| **G09** | Single Outcome Ownership & 1:1 `displayView()` Lockstep | `CLOSED_LOCALLY` | `ProductionApplication::tick()` menjalankan `pipeline.poll()` → `faultSupervisor.observePipeline()` → post-tick `obs` refresh (`I-08`) → `offlineQueue.stepSync()` dalam 1:1 lockstep per tick; teruji di `test_full_integration` **4/4 PASS** (0 missed snapshot) | Uji integrasi `AT-04`/`AT-05` fisik |
| **G10** | End-to-End Logging, Counter, Timestamp, Cloud & Replay | `CLOSED_LOCALLY (NATIVE)` | `test_full_integration` (**4/4 PASS**) menguji 1 siklus end-to-end online + offline failover + FIFO replay + OLED + same-tick remote `V4=0` pause + fault latch + fault->status OLED re-stage | Uji fisik 15 jeruk (`AT-04`) & router shutoff (`AT-05`) |
| **G11** | Combined RAM / Heap / Stack Budget | `STATIC_VERIFIED_PENDING_RUNTIME` | `esp32doit-devkit-v1`: `RAM 23.7% (77,772 B)`, `Flash 87.2% (1,142,425 B)`; `hardware_diagnostics`: `RAM 25.1% (82,292 B)`, `Flash 87.0% (1,140,785 B)`; `timing_14_blynk`: `RAM 16.7% (54,580 B)`, `Flash 77.3% (1,012,573 B)`; Xtensa `sizeof` 14/14 & max frames terukur di [`18r3-integrity.txt`](evidence/18r3-integrity.txt) | Pengukuran `ESP.getMinFreeHeap()` & stack HWM runtime `>= 30` siklus |
| **G12** | Secrets Configuration Example & Hygiene | `CLOSED_LOCALLY` | [`Secrets.hpp.example`](../../../code_hardware/include/config/Secrets.hpp.example), `isPlaceholderNetworkSecret()`, `NO_SECRETS_TRACKED_OR_PRESENT_OK`, guard di `check_xtensa_integrity.py` & `export_arduino_ino.py` | Pengisian lokal `Secrets.hpp` oleh operator saat uji |
| **G13** | Calibration Configuration (`STD-CAL-01`) | `PENDING_PHYSICAL_VALIDATION` | Seluruh profil produksi terkunci `CalibrationOrigin::Provisional`; protokol [`Stage 5B`](../../006-stage-05-calibration/final/empirical-protocol.md) siap | Eksekusi bench fisik Stage 5B + izin Doni |
| **G14** | Actual RF Model Handover (`Stage 8B`) | `PENDING_AI_HANDOFF` | `RandomForestClassifier` produksi terkunci `ModelNotReady`; panduan [`07-model-integration.md`](../../../code_hardware/docs/07-model-integration.md) siap | Handoff `RfModel.hpp` + golden vectors dari tim AI |
| **G15** | Build, Flash, Bring-Up & Operator Recovery Guide | `CLOSED_LOCALLY` | Dokumen ini (`002-deployment-readiness-and-operator-guide.md`) dengan seluruh pin `Pins.hpp`, `Failure Reason` aktual, checklist 3-langkah servo, dan prosedur Serial/CSV | Validasi lapangan saat commissioning pertama |
| **G16** | Deliverable `.ino` Sesuai Soal PAS (Bagian E) | `CLOSED_LOCALLY` | [`export_arduino_ino.py`](../../../code_hardware/scripts/export_arduino_ino.py), `test_export_arduino_ino.py` **7/7 PASS** (standar & `-O`), kompilasi Xtensa per-unit bundel `.ino` **28/28 unit PASS (0 errors, 0 warnings)** ([`18r3-ino-compile-check.txt`](evidence/18r3-ino-compile-check.txt)) | Konfirmasi format dosen + `arduino-cli` link check + paket final pasca Stage 18 |
| **G17** | Interactive Hardware Diagnostics (`STD-DIAG-01`) | `CLOSED_LOCALLY` | [`HardwareDiagnostics.{hpp,cpp}`](../../../code_hardware/src/diagnostics/HardwareDiagnostics.cpp), [`hardware_diagnostics.cpp`](../../../code_hardware/test/hardware/hardware_diagnostics.cpp) (`applyDiagnosticActuatorContainment`, deferred Menu 11 `PollingBlynk`, S1-confirmed S2 interlock, non-blocking Menu 15), `test_hardware_diagnostics` **7/7 PASS**, `DIAGNOSTIC_EXCLUSION_FROM_PRODUCTION_ELF_OK (0/7 leaked)`, `HARDWARE_DIAGNOSTICS_ELF_VERIFIED_OK` | Eksekusi interaktif pada ESP32 fisik + izin bench |
