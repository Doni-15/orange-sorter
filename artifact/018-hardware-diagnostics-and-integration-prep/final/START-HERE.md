# START HERE — Orange Sorter Hardware Bring-Up, Diagnostics & Deployment Handoff

- **Paket Snapshot:** `018 — Full Software Integration & Interactive Hardware Diagnostics (STD-DIAG-01)`
- **Status Snapshot:** **`LOCAL ACCEPTED AND ARCHIVED`** (`PARTIAL` — menunggu eksekusi fisik, kalibrasi `Stage 5B`, model RF aktual `Stage 8B`, dan uji akademik `Stage 17–18`)
- **Gates Terkunci:** Production Timing Gate **`OPEN`** · Production Firmware **`DISARMED`** · Kalibrasi **`Provisional`** · Model RF **`ModelNotReady`**
- **Aturan Emas Keselamatan:** Jalankan urutan **1 → 15** secara berurutan. **Jangan pernah** menyunting kode secara ad-hoc untuk melewati readiness gate, interlock S1/S2, atau otorisasi lokal.

---

## 1. File dan Konfigurasi yang Harus Dipersiapkan

1. **Workspace & Toolchain:**
   - Pastikan berada di root repository (`code_hardware/platformio.ini` tersedia) atau gunakan salinan reproducible [`source/code_hardware/`](source/code_hardware/) dengan PlatformIO CLI (`pio`) dan Python 3.
   - Versi platform & library terkunci otomatis oleh [`source/code_hardware/platformio.ini`](source/code_hardware/platformio.ini) (`espressif32@8.0.0`, `Adafruit TCS34725@1.4.4`, `Adafruit BusIO@1.17.4`, `Adafruit SSD1306@2.5.18`, `Adafruit GFX Library@2.0.0`, `ESP32Servo@6.0.0`, `Blynk@1.4.0`).
2. **File Kredensial Lokal (Wajib Gitignored):**
   - Salin template [`guides/Secrets.hpp.example`](guides/Secrets.hpp.example) (atau `code_hardware/include/config/Secrets.hpp.example`) menjadi `code_hardware/include/config/Secrets.hpp` **secara lokal saja** saat siap menguji WiFi/NTP/Blynk.
   - Pastikan `git status --short` **tidak pernah** menampilkan `Secrets.hpp`. Tanpa `Secrets.hpp` (atau jika masih berisi `REPLACE_ME` / `REPLACE_WITH_*`), firmware tetap build & boot aman dalam mode offline-only (menolak jaringan secara fail-closed).
3. **Panduan Pendukung dalam Paket Ini:**
   - Wiring pin-by-pin: [`guides/wiring-guide.md`](guides/wiring-guide.md)
   - Panduan lengkap operator & troubleshooting: [`002-deployment-readiness-and-operator-guide.md`](002-deployment-readiness-and-operator-guide.md)
   - Protokol kalibrasi fisik & 5 template CSV: [`guides/calibration-empirical-protocol.md`](guides/calibration-empirical-protocol.md) & `guides/calibration-templates/`
   - Integrasi model RF tim AI: [`guides/rf-model-integration-guide.md`](guides/rf-model-integration-guide.md) & [`guides/ai-team-handoff.md`](guides/ai-team-handoff.md)
   - Dashboard Blynk `V0–V14`: [`guides/blynk-dashboard-configuration-guide.md`](guides/blynk-dashboard-configuration-guide.md)

---

## 2. Pemeriksaan Wiring dan Kelistrikan (Wajib Sebelum Power-On)

Ikuti penuh [`guides/wiring-guide.md`](guides/wiring-guide.md) dan [`002-deployment-readiness-and-operator-guide.md`](002-deployment-readiness-and-operator-guide.md#3-electrical-preflight-checklist-wajib-sebelum-power-on--flash):

- [ ] **Rail A vs Rail B Terpisah:** Rail A = USB laptop ke ESP32 + `3.3 V` ESP32 ke `TCS34725` (dan OLED optional). Rail B = PSU/charger eksternal `5 V >= 2 A` (mode `5 V` murni, tanpa trigger fast charging `9/12 V`) ke terminal distribusi untuk `S1 SG90`, `S2 MG996R`, dan `HC-SR04 VCC`. Jalur positif Rail A dan Rail B **tidak disatukan**; arus servo **tidak melewati** breadboard/pin `3V3`/`VIN` ESP32.
- [ ] **Star Ground (Common GND):** Seluruh `GND` (ESP32, Rail B, `TCS34725`, `HC-SR04`, `S1`, `S2`) bertemu pada satu simpul `GND` bersama.
- [ ] **Kapasitor Decoupling Rail B:** `1000 µF` (perhatikan polaritas `+/-`) dan `2× 100 nF` terpasang paralel pada bus `5 V–GND` Rail B.
- [ ] **Pembagi Tegangan `HC-SR04 ECHO` (`5 V -> 3.125 V`):** `ECHO -> 1.2 kΩ -> GPIO 18` dan `GPIO 18 -> 2.0 kΩ -> GND`. Ukur kontinuitas & tegangan dengan multimeter **sebelum** kabel disambungkan ke `GPIO 18`.
- [ ] **Pin GPIO Terkunci (`code_hardware/include/config/Pins.hpp`):**
  - `GPIO 21` = I²C `SDA`, `GPIO 22` = I²C `SCL` (`100 kHz`, `TCS34725 0x29`, optional `SSD1306 0x3C`)
  - `GPIO 5` = `HC-SR04 TRIG`, `GPIO 18` = `HC-SR04 ECHO` (melalui pembagi `1.2 kΩ / 2.0 kΩ`)
  - `GPIO 23` = `S1 SG90` PWM, `GPIO 19` = `S2 MG996R` PWM
- [ ] **Horn Servo Dilepas:** Sebelum kalibrasi endpoint `S1`/`S2` selesai, lepas horn/lengan mekanis dari kedua servo agar bebas benturan stopper PVC.
- [ ] **Multimeter Siap:** Pantau tegangan Rail B selama gerak servo (`V_load >= 4.75 V`). Hentikan pengujian jika tegangan jatuh `< 4.75 V`.

---

## 3. Build dan Upload `hardware_diagnostics` (`STD-DIAG-01`)

Jalankan dari root repository (atau ganti `code_hardware` menjadi `artifact/018-hardware-diagnostics-and-integration-prep/final/source/code_hardware`):

```bash
# 1. Build firmware diagnostik interaktif (verifikasi 0 error, 0 project warnings)
pio run -d code_hardware -e hardware_diagnostics

# 2. Upload ke ESP32 setelah seluruh checklist Langkah 2 lulus & port sesuai (mis. /dev/ttyUSB0 atau COM3)
pio run -d code_hardware -t upload -e hardware_diagnostics --upload-port /dev/ttyUSB0
```

> [!NOTE]
> Biner baseline siap-inspeksi tersedia di [`binaries/hardware_diagnostics/firmware.bin`](binaries/hardware_diagnostics/firmware.bin) (tanpa kredensial WiFi/Blynk). Untuk menguji menu `09`–`11` dengan WiFi/Blynk aktual, isi `code_hardware/include/config/Secrets.hpp` terlebih dahulu lalu jalankan `pio run` di atas untuk rebuild.

---

## 4. Membuka Serial Monitor

```bash
pio device monitor -d code_hardware -b 115200
```

- Pengaturan terminal (bila memakai Arduino Serial Monitor / PuTTY / minicom): **`115200 baud`**, `8N1`, akhiri baris dengan **`LF` (`Newline`)** atau `CRLF`.
- Saat boot, firmware menampilkan daftar menu otomatis dengan status **`AUTO-SORTING: DISARMED`** dan **nol gerakan servo** (`S1`/`S2` tetap `INPUT`). Ketik `?` atau `MENU` kapan saja untuk menampilkan ulang daftar menu.

---

## 5. Daftar Menu Interaktif `00`–`18` dan `12S`

| Kode | Komponen / Pengujian | Domain Verifikasi | Perilaku & Aturan Verdict Jujur |
|---|---|---|---|
| `00` / `ABORT` | Immediate Safe Containment | `Software check` | Preempt kapan saja; panggil `FaultSupervisor::evaluateStateContainment()` + `holdCommand()` pada ramp aktif (nol unconditional detach / blind close; membatalkan konfirmasi `S1`). |
| `01` | S1 Gate Open / Close (`GPIO 23`) | `Operator-confirmed` | Checklist pra-gerak **3 langkah** → ramp produksi `S1` (open → settle → close) → verifikasi kembali `Closed` → verdict operator `Y/N/S`. Konfirmasi `Y` membuka prasyarat `S1` bagi `02`–`05`. |
| `02` | S2 Guide → W1 Mentah (`-35°`, `GPIO 19`) | `Operator-confirmed` | **Terkunci interlock** kecuali `S1` `gateReady && Closed && !moving` **dan** `01` telah dikonfirmasi `Y` → checklist 3 langkah → ramp `S2` → verdict `Y/N/S`. |
| `03` | S2 Guide → W2 Set. Matang (`0°`) | `Operator-confirmed` | Sama seperti `02` (interlock S1 + checklist 3 langkah + verdict `Y/N/S`). |
| `04` | S2 Guide → W3 Matang (`+35°`) | `Operator-confirmed` | Sama seperti `02` (interlock S1 + checklist 3 langkah + verdict `Y/N/S`). |
| `05` | S2 Guide → Standby (`0°`) | `Operator-confirmed` | Sama seperti `02` (interlock S1 + checklist 3 langkah + verdict `Y/N/S`). |
| `06` | `TCS34725` RGBC (`0x29`, 10× avg) | `Measured hardware` | Menguji `readRaw()` & `readAveraged(10)`. Sebelum Stage 5B hanya melapor `RAW_ONLY_UNCALIBRATED` (tidak mengklaim akurasi terkalibrasi). |
| `07` | `HC-SR04` Distance (`TRIG=5`, `ECHO=18`) | `Measured hardware` | Menguji jarak mentah (`mm`). Sebelum Stage 5B hanya melapor `RAW_ONLY_UNCALIBRATED` (bukan PASS akurasi EC-01). |
| `08` | `SSD1306 OLED` (`0x3C`) | `Operator-confirmed` | Jika OLED tidak terpasang (MVP deferred) → `SKIPPED`; jika terdeteksi → render frame uji + verifikasi koeksistensi `TCS34725` nyata + verdict `Y/N/S`. |
| `09` | WiFi Connectivity (Core-0) | `Measured hardware` | Koneksi non-blocking AP 2.4 GHz + validasi IP non-zero; placeholder/kosong → `BLOCKED`; **0 sesi/lalu lintas Blynk**. |
| `10` | NTP Time Sync (WIB `UTC+7`) | `Measured hardware` | Wajib `SNTP_SYNC_STATUS_COMPLETED` sesi aktif (kebal RTC hangat); gagal → `FAIL`/`BLOCKED` dengan fallback uptime jujur. |
| `11` | Blynk Cloud (Isolated Test Device) | `Cloud dashboard` | Meminta konfirmasi `Y` bahwa target adalah **test device terisolasi** sebelum `CloudClient::begin()` → `PollingBlynk` TLS → kirim probe pin ke Core 0 → verdict dashboard `Y/N/S`. |
| `12` | AI Actual Model Check | `Software check` | Wajib **`BLOCKED`** (`ModelNotReady`) sebelum Stage 8B selesai. |
| `12S` | AI Synthetic Software Fixture | `Software check` | Uji deterministik 9 kombinasi + `Unknown` berlabel `SYNTHETIC_SOFTWARE_ONLY` (bukan bukti akurasi RF produksi). |
| `13` | Logger & Counter (Isolated) | `Software check` | Verifikasi 24-col CSV & counter pada instance diagnostik lokal (0 kontaminasi produksi). |
| `14` | Offline Queue & Replay (Isolated) | `Software check` | Verifikasi FIFO 64-slot, `RejectNewest`, & preservasi timestamp (0 kontaminasi produksi). |
| `15` | Controlled Integrated Sorting Cycle | `Operator-confirmed` | Memeriksa seluruh readiness gate (`Timing`, `Calibration`, `Model`, `Sensor`, `Actuator`); otomatis **`BLOCKED`** bila gate terbuka; non-blocking & dapat di-abort lewat `00`. |
| `16` | Session Summary & CSV Export | `Software check` | Mencetak tabel seluruh 19 slot + blok CSV 9-kolom (`BEGIN_DIAG_CSV`..`END_DIAG_CSV`). |
| `17` | Boot & I²C Bus Self-Check | `Measured hardware` | Pasif read-only (0 gerak servo): scan I²C `0x29`/`0x3C`, cek heap, verifikasi latch boot `DISARMED=1`. |
| `18` | Safe Fault & Containment Check | `Software check` | Verifikasi `evaluateStateContainment()` & penolakan bypass remote `V4=1`. |

**Urutan commissioning yang disarankan:** `17` → `06` → `07` → `08` → `01` (horn dilepas dulu) → `02`–`05` → `09` → `10` → `11` (test device terisolasi) → `12` → `12S` → `13` → `14` → `18` → `16`.

---

## 6. Konfirmasi Pengujian `Y` / `N` / `S`

1. **Checklist Pra-Gerak Servo (`01`–`05`) — Wajib 3 Langkah:**
   - `[SAFETY 1/3]` Konfirmasi kesiapan kelistrikan (Rail B `5 V >= 2 A`, Star GND, divider ECHO) → balas `Y` (atau `N`/`00`).
   - `[SAFETY 2/3]` Konfirmasi chamber & jalur gerak servo kosong → balas `Y`.
   - `[SAFETY 3/3]` Konfirmasi horn dilepas / endpoint aman → balas `Y`.
2. **Verdict Pengamatan Fisik / Dashboard (`01`–`05`, `08`, `11`, `15`):**
   - `Y` = **`PASS`** — operator mengamati langsung gerak fisik / tampilan OLED / pembaruan dashboard Blynk yang benar.
   - `N` = **`FAIL`** (`OperatorObservedMismatch`) — gerakan/tampilan tidak sesuai.
   - `S` = **`SKIPPED`** — pengujian dilewati secara sadar oleh operator.
   - Batas waktu konfirmasi: **`30 detik`**; melewati batas waktu memicu abort otomatis aman (`ConfirmationTimeout`).

---

## 7. Abort, Retest, Summary, dan CSV Export

- **Abort Kapan Saja (`00` atau `ABORT`):** Membekukan ramp servo aktif via `holdCommand()` (`applyDiagnosticActuatorContainment()`), membatalkan konfirmasi `S1`, menghentikan sesi `PollingBlynk`/siklus `15`, dan mencatat status `ABORTED`. *(Untuk bahaya fisik darurat, segera cabut suplai daya Rail B.)*
- **Individual Retest:** Ketik ulang nomor tes mana saja (mis. `06` atau `01`) untuk mengulang tes secara terpisah tanpa restart atau edit kode.
- **Session Summary & CSV Export (`16`):** Ketik `16` + `Enter`, lalu salin seluruh baris antara penanda `BEGIN_DIAG_CSV` dan `END_DIAG_CSV` ke file lokal (mis. `diag-session-YYYYMMDD.csv`) untuk arsip commissioning. Format 9 kolom RFC-4180:
  `test_id,component,expected_behavior,actual_observation,verification_domain,status,failure_reason,timestamp_uptime_ms,version_info`

---

## 8. Timing Qualification (`[env:timing_10a]` & `[env:timing_14_blynk]`)

1. **Option A Acquisition Timing (`[env:timing_10a]`):**
   - Build & upload: `pio run -d code_hardware -t upload -e timing_10a --upload-port /dev/ttyUSB0`
   - Jalankan prosedur lengkap [`guides/empirical-protocol-stage10a-timing.md`](guides/empirical-protocol-stage10a-timing.md) untuk mengukur langsung Option A: healthy tick `<= 4.000 us`, healthy gap `<= 5.000 us`, authorized fault tick `<= 8.000 us`, authorized fault gap `<= 10.000 us`, local stop `<= 18.000 us`, publication `< 2.500 ms`, ping interval `>= 61.000 us`.
2. **Core-0 WiFi/NTP/Blynk Timing (`[env:timing_14_blynk]`):**
   - Pastikan `Secrets.hpp` menunjuk **isolated test device Blynk** (bukan dashboard produksi).
   - Build & upload: `pio run -d code_hardware -t upload -e timing_14_blynk --upload-port /dev/ttyUSB0`
   - Di Serial Monitor (`115200 bps`), jalankan perintah `w` (WiFi), `n` (NTP), `c` (Blynk connect), `r` (`100× Blynk.run()`), `v` (`15× virtualWrite`), `h` (heap & stack HWM), `d` (disconnect), serta skenario reconnect storm, AP tanpa internet, dan OLED coexistence pada [`002-deployment-readiness-and-operator-guide.md`](002-deployment-readiness-and-operator-guide.md#8-empirical-verification-checklist-target-esp32-nyata--status-pending_physical_validation) dan [`guides/empirical-protocol-stage13-wifi-ntp.md`](guides/empirical-protocol-stage13-wifi-ntp.md) – [`guides/empirical-protocol-stage16-fault-jam.md`](guides/empirical-protocol-stage16-fault-jam.md).

---

## 9. Physical Calibration (`Stage 5B` — `STD-CAL-01`)

Ikuti penuh [`guides/calibration-empirical-protocol.md`](guides/calibration-empirical-protocol.md) dan catat data asli ke 5 template CSV di `guides/calibration-templates/`:

1. **Warna `TCS34725`:** Referensi hitam & putih + minimal `9` jeruk uji (3 per kelas), rata-rata `10×` pembacaan per buah, pastikan Clear tidak jenuh.
2. **Ukuran `HC-SR04` EC-01:** Ukur `alpha` dan `d0` aktual serta bandingkan diameter EC-01 terhadap jangka sorong pada minimal `9` jeruk uji beragam ukuran.
3. **Mekanik Servo `S1`/`S2`:** Gunakan `smoke_06_servo_s1` / `smoke_07_servo_s2` (horn terlepas terlebih dahulu) untuk kalibrasi pulse envelope, lalu verifikasi berbeban (`V_load >= 4.75 V`) dan ukur window clearance (`gateClearanceMs`, `closedAllowanceMs`, `downstreamClearanceMs`) serta batas deteksi jam.
4. **Promosi Profil Kalibrasi:** Hanya setelah data fisik disetujui, promosikan profil `CalibrationOrigin::Provisional` menjadi `CalibrationOrigin::Physical` ber-provenance (termasuk promosi validasi `FruitPresenceTracker::validConfiguration()` dari `Synthetic` ke `Physical` bersamaan dengan profil Stage 5B).

---

## 10. Actual RF Model Integration (`Stage 8B`)

Ikuti penuh [`guides/rf-model-integration-guide.md`](guides/rf-model-integration-guide.md) dan [`guides/ai-team-handoff.md`](guides/ai-team-handoff.md):

1. Terima `code_hardware/include/classification/RfModel.hpp` zero-heap hasil training offline di luar ESP32 beserta `5–10` golden test vectors dan metadata versi model/dataset (zero leakage terhadap 30 jeruk uji akhir).
2. Verifikasi **100% prediction parity** Python RF vs C++ `RandomForestClassifier` melalui:
   ```bash
   pio test -d code_hardware -e native -f native/test_classification
   pio test -d code_hardware -e native
   bash code_hardware/scripts/verify_native_sanitizers.sh
   ```
3. Dokumentasikan analisis minimal `1` kasus salah klasifikasi (Soal Tahap 2) dan aktifkan `RandomForestClassifier::isReady()` hanya setelah parity 100% terbukti.

---

## 11. Konfigurasi WiFi dan Blynk

1. Buat Template, Device, dan Datastream **`V0–V14`** serta widget (`Value Display`, `Gauge`, `LED`, `SuperChart`, `Terminal`, dan switch `V4` Auto Mode) persis sesuai [`guides/blynk-dashboard-configuration-guide.md`](guides/blynk-dashboard-configuration-guide.md).
2. Pastikan `code_hardware/include/config/Secrets.hpp` lokal berisi kredensial AP 2.4 GHz dan device Blynk target yang valid (bukan placeholder `REPLACE_*`), serta pastikan `git ls-files | grep Secrets.hpp` kosong.
3. Ingat: koneksi menggunakan **TLS-only** (`useTls == true`, verifikasi CA & hostname aktif, nol `setInsecure()`), dan lokal `Blynk.virtualWrite()` tetap berstatus `LocallySubmitted` hingga diverifikasi di dashboard.

---

## 12. Build Ulang Production Firmware

```bash
# 1. Build firmware produksi dengan konfigurasi kalibrasi, model RF, dan Secrets.hpp lokal
pio run -d code_hardware -e esp32doit-devkit-v1

# 2. Verifikasi ukuran RAM/Flash & pastikan Secrets.hpp tetap tidak ter-track Git
git status --short

# 3. Audit isolasi ELF produksi (jika Secrets.hpp belum ada di disk, jalankan penuh):
timeout 180 python3 -u -B code_hardware/scripts/check_xtensa_integrity.py
# Catatan: check_xtensa_integrity.py sengaja memblokir keberadaan Secrets.hpp di disk sebagai
# pagar CI. Bila Secrets.hpp lokal sudah ada untuk upload, pastikan 0 simbol diagnostik bocor:
~/.platformio/packages/toolchain-xtensa-esp-elf/bin/xtensa-esp32-elf-nm \
  code_hardware/.pio/build/esp32doit-devkit-v1/firmware.elf | grep -E "HardwareDiagnostics|ServoSmoke|gDiagSink" || echo "CLEAN: 0 diagnostic symbols"
```

---

## 13. Flashing dalam Kondisi `DISARMED`

```bash
pio run -d code_hardware -t upload -e esp32doit-devkit-v1 --upload-port /dev/ttyUSB0
pio device monitor -d code_hardware -b 115200
```

- Firmware produksi **wajib boot dalam status `DISARMED`** (`S1` dan `S2` pada `INPUT`, `OrangeSorter` tidak bergerak otomatis, Core-0 network worker berjalan terisolasi tanpa mengganggu Core 1).
- Verifikasi pesan startup Serial menunjukkan `BOOT_DISARMED`, I²C `TCS34725` terdeteksi (`0x29`), `Wire.setTimeOut(2)` aktif pasca cold init, dan nol gerakan servo.

---

## 14. Local Readiness dan Operator Arming Procedure (Setelah Seluruh Physical Gates Terpenuhi)

Firmware menegakkan otorisasi arming **fail-closed** secara atomik melalui `ProductionApplication::requestArm(gates, localOperatorConfirmed)` → `FaultSupervisor::attemptRecovery(req)` tanpa jalan pintas:

1. **Prasyarat Wajib yang Harus Bernilai Benar Bersamaan (Nol Bypass Ad-Hoc):**
   - `productionTimingGateClosed == true` *(didukung bukti empiris Langkah 8)*
   - `physicalCalibrationVerified == true` *(profil `CalibrationOrigin::Physical` Langkah 9)*
   - `actualModelReady == true` *(paritas 100% `RfModel.hpp` Langkah 10)*
   - `colorSensorReady == true` & `sizeSensorReady == true` *(tanpa fault I²C / echo)*
   - `gatePathClear == true`, `downstreamClear == true`, `presenceDrained == true` *(ruang ukur dan jalur keluar terkonfirmasi kosong)*
   - `hardwareFaultPinActive == false`, `localStopRequested == false`, `faultSupervisor.hasLatchedFault() == false`
   - `localOperatorConfirmed == true` *(otorisasi operator **lokal** eksplisit — tombol Blynk `V4=1` **selalu ditolak** untuk menghapus fault atau meng-arming sistem)*
2. **Pemulihan Setelah Fault/Jam (`FaultSupervisor`):**
   - Putus Rail B bila perlu, kosongkan ruang ukur & chute secara manual, periksa tegangan Rail B `>= 4.75 V`, lalu lakukan pemulihan melalui `FaultSupervisor::attemptRecovery()` dengan 10 prasyarat lokal terpenuhi. Setelah reset/reboot, sistem selalu kembali ke `DISARMED`.

---

## 15. Stage 17 dan Stage 18 (Academic Integration & Physical Acceptance)

1. **Stage 17 — Full System Integration (`AT-04` & `AT-05`):**
   - **`AT-04`:** Jalankan **15 jeruk berturut-turut**; catat per buah (`R, G, B, ukuran, kategori, posisi servo, waktu`) dan buktikan paritas 100% antara Serial CSV, Counters, OLED (bila terpasang), Blynk Mobile + Web, dan isi fisik wadah `W1`/`W2`/`W3`.
   - **`AT-05`:** Putus koneksi WiFi/router di tengah sesi; pastikan penyortiran lokal tetap lancar tanpa stall, record tertampung di `OfflineRecordQueue` (FIFO 64 slot), dan tersinkronisasi oldest-first saat koneksi pulih tanpa duplikasi counter/Serial log.
2. **Stage 18 — Physical Acceptance & Final Academic Evaluation (`AT-06`):**
   - Gunakan **30 jeruk fisik baru yang belum pernah dipakai untuk kalibrasi/training** (`10` Mentah, `10` Setengah Matang, `10` Matang — zero data leakage).
   - Susun **Confusion Matrix `3×3` yang jujur** (dilarang membuang kegagalan dari denominator) dan analisis **minimal 3 sumber kesalahan** beserta mitigasinya.
   - Kemas laporan BAB 1–6 (PDF), bukti uji, screenshot dashboard Blynk aktual, dan bundel kode `.ino` final menggunakan `code_hardware/scripts/export_arduino_ino.py` (contoh hasil ekspor revisi `18r3` tersedia di [`arduino-ino/OrangeSorter/`](arduino-ino/OrangeSorter/)).
