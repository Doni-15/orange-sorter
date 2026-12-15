# Rencana Stage 1 — Driver raw TCS34725

> Setelah Doni menyetujui rencana, gunakan `executing-plans` dan `test-driven-development` secara manual. Checklist di dokumen ini menggantikan task artifact AGY untuk sesi Codex.

- Dicatat pada 11 Desember 2026, 17:20:39 WIB (`UTC+07:00`). Runtime Codex.
- Jenis pekerjaan perencanaan dan pemulihan konteks. Status `AWAITING_APPROVAL`. Persetujuan implementasi belum diberikan.
- **Tujuan** — menyediakan `ColorSensor::begin()`, `isReady()`, dan `readRaw()` agar firmware memiliki satu sumber pembacaan RGBC 16-bit yang dapat membedakan data valid dari kegagalan sensor.
- **Arsitektur** — satu driver C++17 di atas `Wire` ESP32. Driver memeriksa identitas, status konversi, dan hasil transfer. Harness yang sudah ada menampilkan hasil di Serial, sementara test native memberi respons bus terkontrol ke driver yang sama.
- **Acuan** — [AGENTS.md](../../AGENTS.md), [laporan bootstrap](../000-bootstrap/001-bootstrap-report.md), [Stage 1 roadmap](../../code_hardware/docs/10-development-roadmap.md#stage-1--low-level-color-sensor-driver-tcs34725), dan [kontrak ColorSensor](../../code_hardware/include/hardware/ColorSensor.hpp).

## Baseline dan bukti recovery

- Repository `Doni-15/orange-sorter`, branch `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`, sama dengan ref lokal `origin/master`. Awal dan akhir planning, `git status --short` memiliki lima entri untracked yang sama: `.agents/`, `AGENTS.md`, `artifact/`, `skills-main/`, dan `superpowers-main/`. Perubahan yang dibuat dalam sesi ini berada di dokumen plan dan indeks di `artifact/`. `git diff --exit-code HEAD -- code_hardware simulasi_opengl` keluar `0` tanpa diff. Laporan bootstrap dipertahankan.
- Satu-satunya source produksi firmware adalah [main.cpp](../../code_hardware/src/main.cpp), yang mencetak banner dan idle. Header mendeklarasikan driver tanpa definisi. [PlatformIO](../../code_hardware/platformio.ini) memakai `espressif32@8.0.0` dan memisahkan target produksi, target smoke, serta `[env:native]`. `smoke_02` memindai bus, `smoke_03` membaca sensor lewat Adafruit, dan `smoke_05` memakai bus yang sama untuk OLED. [Smoke warna](../../code_hardware/test/hardware/smoke_03_tcs34725.cpp) · [Test native saat ini](../../code_hardware/test/native/test_models_compile/test_main.cpp)
- Pemeriksaan Python read-only keluar `0` setelah mem-parsing TOML dan diagram, memeriksa keberadaan komponen TCS34725 dan SSD1306, serta menghitung batas ADC nominal `21.504`. [wokwi.toml](../../code_hardware/wokwi.toml) menunjuk `smoke_02_i2c_scan`, sedangkan [docs/05](../../code_hardware/docs/05-wokwi.md) mendeskripsikan target awal produksi. Gunakan target aktual untuk baseline scan, lalu target `smoke_03_tcs34725` di salinan uji.
- Build, native runtime, Wokwi runtime, dan bench baru berstatus `NOT RUN`. Hasil di laporan bootstrap bersifat historis. `pio` dan `wokwi-cli` ada di `PATH`. Ketersediaan lisensi, runtime, board, dan akses bench belum diperiksa. Blynk `N/A` untuk Stage 1.

## Batas scope dan dependensi

- Bus bersama SDA/SCL `21/22` pada `100 kHz` saat diinisialisasi oleh driver. TCS34725 `0x29`, ID `0x44`. Pertahankan API publik, nilai enum `ColorSensorError`, dan model `ColorReading`. Gunakan satu pemanggil bus secara berurutan sesuai arsitektur firmware saat ini.
- Exposure awal `50,4 ms` (`ATIME=0xEB`, 21 siklus dari nominal 50 ms) dan gain `4×` (`CONTROL=0x01`). Ambil nilai nominal dari konfigurasi proyek. Batas Clear efektif yang diusulkan adalah `min(kTcs34725SaturationGuard, kTcs34725MaxAdcCount, (256 − ATIME) × 1024)` dengan aritmetika cukup lebar. Ini mempertahankan guard `60.000` sebagai batas atas dan menangkap clipping `21.504` pada exposure nominal. Persetujuan rencana mencakup interpretasi guard ini karena roadmap hanya menyebut ambang `60.000`.
- `readAveraged()`, rata-rata 10×, jaminan antar-sampel berasal dari konversi berbeda, dan kalibrasi putih/hitam tetap di Stage 5. Stage 1 menjadi fondasi bagi akuisisi Stage 6 dan classifier Stage 8. Stage 3 membutuhkan koeksistensi OLED pada bus `0x3C`. Random Forest dan HC-SR04 tidak menjadi prasyarat Stage 1.
- Entry point produksi tetap idle sampai integrasi yang dijadwalkan. FSM, aktuator, OLED produksi, cloud, OpenGL, model WASM, dan perubahan wiring berada di luar scope. Pertahankan pin dan versi paket yang sudah terpasang.

## Alternatif dan keputusan yang diusulkan

1. **`Adafruit_TCS34725` seperti smoke test.** Ringkas dan sudah dipakai proyek. Source paket `1.4.4` yang dibaca menunjukkan `read8()` dan `read16()` mengabaikan hasil `write_then_read()`. `getRawData()` memakai empat transfer dan menunggu satu periode integrasi. Jalur itu tidak cukup untuk menjamin `valid=false` ketika transfer gagal.
2. **`Adafruit_I2CDevice` dari BusIO `1.17.4`.** `write_then_read()` menyampaikan status transfer dan dapat membawa 8 byte. Driver tetap perlu menetapkan register, urutan power-on, identitas dan saturasi. `begin()` juga memanggil `Wire.begin()`. Alternatif ini menyediakan operasi yang relevan dengan satu lapisan tambahan dan deteksi alamat berbasis `bool`.
3. **`Wire` langsung — rekomendasi.** Gunakan operasi register minimum dan rutin kecil untuk read/write terperiksa di `ColorSensor.cpp`. Transfer blok lewat command auto-increment `0xB4`, decode `C/R/G/B` little-endian. Pada ESP32, `endTransmission(false)` menyiapkan repeated start, sedangkan transfer dilakukan saat `requestFrom()` dan diverifikasi dari jumlah byte yang diterima. Pendekatan ini memberi kontrol atas kegagalan transfer dan lifecycle bus bersama dengan memakai Arduino Core yang sudah tersedia. Test mengganti batas `Wire` dan waktu, tanpa menambah interface virtual pada firmware.

Referensi lokal yang diperiksa untuk keputusan ini mencakup `Adafruit_TCS34725.cpp/.h` dan `Adafruit_I2CDevice.cpp` di `code_hardware/.pio/libdeps/smoke_03_tcs34725/`, serta `libraries/Wire/src/Wire.cpp` pada paket Arduino ESP32 terpasang. [Source chip Wokwi](../../code_hardware/simulation/wokwi/chips/tcs34725.chip.c) menunjukkan snapshot register, `AVALID` dan rumus batas ADC.

## File yang direncanakan setelah approval

| Path di `code_hardware/` | Dampak |
|---|---|
| `src/hardware/ColorSensor.cpp` | Baru. Implementasi tiga metode Stage 1 dan transfer register terperiksa. |
| `include/hardware/ColorSensor.hpp` | Perbarui komentar metode Stage 1. Pertahankan signature, enum dan `readAveraged()`. |
| `include/config/HardwareConfig.hpp` | Klarifikasi hubungan guard `60.000` dengan batas ADC per exposure. Pertahankan nilai nominal dan konstanta modul lain. |
| `platformio.ini` | Tambah source driver hanya ke filter `smoke_03`. Untuk native, gunakan `test_build_src = yes` dan filter driver tanpa `src/main.cpp`, dengan include path shim khusus native. |
| `test/native/test_color_sensor/test_main.cpp` dan `test/native/support/{Arduino,Wire}.h` | Test Unity dan shim minimal untuk transport serta waktu. Test native bawaan tetap dijalankan. |
| `test/hardware/smoke_03_tcs34725.cpp` | Setelah baseline direkam, alihkan smoke warna ke API produksi. Cetak status, RGBC, dan hasil cek ACK OLED lewat Logger yang ada. |

`src/main.cpp`, `Pins.hpp`, `ColorReading.hpp`, smoke lain, `wokwi.toml`, `diagram.json`, paket WASM, vendor, dan roadmap berada di luar daftar edit. Buat override target dan fixture sensor-absen di salinan proyek uji bila dibutuhkan.

## Langkah dan acceptance criteria

### 1. Baseline sebelum edit

- [ ] Setelah approval tercatat, cek ulang HEAD, status, diff, dan ketersediaan paket lokal. Jalankan dari `code_hardware/`: `pio test -e native`, `pio run -e esp32doit-devkit-v1`, `pio run -e smoke_02_i2c_scan`, dan `pio run -e smoke_03_tcs34725`. Harapan baseline software adalah exit `0`. Catat kegagalan baseline sebelum menyentuh driver.
- [ ] Jalankan smoke 02 dan 03 lama di Wokwi sesuai akses yang tersedia. Rekam scan `0x29` dan `0x3C`, ID `0x44`, exposure, dan perubahan RGBC saat slider bergerak. Jika Wokwi belum dapat dijalankan, tandai prasyarat runtime roadmap sebagai belum terpenuhi dan laporkan hambatannya.

### 2. Driver dan regresi native

- [ ] Tulis test Unity terlebih dahulu. Gunakan source driver yang sama dengan build ESP32 dan shim sebatas I²C/clock. Jalankan `pio test -e native -f native/test_color_sensor` dan rekam assertion gagal karena perilaku belum ada. Bila metode belum bisa ditautkan, definisi minimal tanpa perilaku dapat dipakai untuk mencapai assertion. Error kompilasi atau linker tidak dihitung sebagai RED.
- [ ] Implementasikan `ColorSensorError begin()`. Mulai bus dari konfigurasi. Jika bus sudah aktif, pertahankan konfigurasi yang sedang dipakai. Probe alamat dan baca ID. ID berbeda atau alamat NACK mengembalikan `DeviceNotFound`. Kegagalan bus, baca ID, atau tulis konfigurasi mengembalikan `ReadFailed`. Set `initialized_` setelah konfigurasi dan enable berhasil. Terapkan `PON`, warm-up terbatas sekitar `3 ms`, lalu `PON|AEN`.
- [ ] Implementasikan `bool isReady() const` sebagai pemeriksaan inisialisasi berhasil dan alamat masih merespons dengan probe terbatas. `isReady()` memeriksa respons perangkat, sementara kesiapan konversi diperiksa di `readRaw()`. Uji kegagalan konfigurasi parsial dan hilangnya sensor setelah init.
- [ ] Implementasikan `ColorSensorError readRaw(models::ColorReading&)`. Reset output pada awal panggilan. Sebelum init kembalikan `NotInitialized`. Setelah init, bila `AVALID` belum aktif, transfer gagal, atau blok kurang dari 8 byte, kembalikan `ReadFailed` dengan `valid=false`. Setelah transfer gagal secara nyata, invalidasi status init agar pemanggil dapat menjalankan `begin()` kembali. `AVALID` rendah atau saturasi tidak menghapus konfigurasi yang masih valid. Set `capturedAtMs` dari `millis()` saat menerima sampel valid.
- [ ] Pastikan test membuktikan orde kanal dan endian dengan fixture tetap, misalnya blok `56 34 23 01 45 03 67 05` menjadi `C=0x3456`, `R=0x0123`, `G=0x0345`, `B=0x0567`. Test `C=21.503` diterima dan `C=21.504` menghasilkan `Saturated`. Skenario gagal setelah satu sampel sukses harus menghasilkan `valid=false` dan tidak membawa ulang nilai atau timestamp lama. Uji bahwa `begin()` ulang setelah sensor tersedia memulihkan pembacaan.
- [ ] Jalankan ulang suite terfokus sampai GREEN, lalu `pio test -e native`. Periksa filter agar host tidak menautkan entry point Arduino dan firmware ESP32 tidak mengambil shim. Tidak ada penantian konversi di `readRaw()`. Gunakan timeout transfer dari `Wire` yang sudah ada (default source lokal `50 ms` per transaksi) dan pastikan tiap jalur keluar menyelesaikan transaksi atau melepas bus.

### 3. Verifikasi build dan runtime

- [ ] Jalankan `pio run -e esp32doit-devkit-v1`, `pio run -e smoke_03_tcs34725`, dan `pio run -e smoke_02_i2c_scan`. Harapan semua exit `0`. Periksa exit code dan log lengkap. Pastikan harness memanggil driver, target produksi tetap boot foundation, dan smoke scan tetap terisolasi.
- [ ] Di proyek Wokwi uji, cocokkan nilai beberapa slider RGBC dengan Serial dan verifikasi batas Clear `21.503/21.504` dengan `scaleByExposure=0`. Ulangi dengan `tcs1` atau sambungan I²C-nya dihilangkan pada fixture, karena source chip tidak memodelkan putus suplai melalui VCC. Verifikasi kegagalan dilaporkan dan lakukan cek ACK `0x3C` setelah operasi driver pada bus bersama. Catat jenis fixture, target, durasi panggilan saat fault dan log Serial.
- [ ] Dengan izin bench dan flashing tersendiri, jalankan harness pada ESP32 dan TCS34725 aktual dengan rail servo tidak aktif. Periksa respons `0x29`/ID, perubahan RGBC pada dua kondisi cahaya atau target, dan start tanpa sensor dengan sambungan diubah saat daya mati. Catat hasil dan durasi aktual. Status Stage 1 `PARTIAL` bila build/native/Wokwi lulus tetapi bench belum tersedia, sesuai acceptance roadmap yang mencakup sensor fisik.
- [ ] Review diff dan acceptance berdasarkan bukti. Simpan hasil dan persetujuan aktual di dokumen bernomor berikutnya, kemudian perbarui indeks. Setiap domain pengujian punya hasilnya sendiri.

## Risiko, keterbatasan, dan rollback

- **Data siap dan data baru.** `AVALID` menandakan konversi tersedia. Panggilan yang rapat dapat membaca ulang konversi yang sama. Waktu capture adalah uptime. Pengaturan jarak antar-eksposur untuk 10 pembacaan ditangani Stage 5.
- **Bus bersama.** `Wire.begin()` pada bus aktif di core lokal mengembalikan sukses tanpa mengubah pin/clock. Driver tidak boleh menutup bus atau mengubah timeout global ketika gagal. Timeout transfer tidak mencakup perebutan mutex antar-task karena `Wire` menggunakan `portMAX_DELAY` untuk lock internal. Arsitektur Stage 1 memakai akses berurutan. Wokwi memeriksa protokol dan koeksistensi virtual. Bench memeriksa perilaku elektrik dan latensi pada perangkat aktual.
- **Perbedaan perangkat dan model.** Adafruit menerima ID tambahan, sedangkan roadmap mengunci `0x44`. Bila modul fisik menjawab ID lain, rekam ID dan konfirmasi perangkat dengan Doni sebelum memperluas kontrak. Wokwi membantu menguji protokol dan clipping model. Reflectance, gain, dan saturasi optik di ruang ukur tetap memerlukan pengukuran fisik. Parity source C dengan WASM perlu dibuktikan lewat hasil runtime yang dipakai.
- **Rollback** — batasi ke perubahan Stage 1 dengan membalik edit terkait dan mempertahankan perubahan pengguna. Simpan konfigurasi Wokwi aktual melalui salinan uji. Penghapusan file pengguna, reset/clean, commit, dan push memerlukan izin yang sesuai.

## Skill dan handoff

Skill lokal yang dipakai manual dari `superpowers-main/skills/<nama>/SKILL.md` adalah `using-superpowers` untuk recovery, `brainstorming` untuk membandingkan pendekatan, `writing-plans` untuk menyusun rencana, dan `verification-before-completion` untuk membatasi klaim pada bukti aktual. Referensi Codex dan Antigravity serta `skills-main/skills/find-skills/SKILL.md` dibaca untuk routing lokal. Rencana implementasi menggunakan `executing-plans` dan `test-driven-development` dengan referensi `writing-good-tests.md`. Gunakan `systematic-debugging` jika baseline atau hasil driver menyimpang, serta `requesting-code-review` untuk review hasil sesuai otorisasi. Aturan artifact dan approval proyek berlaku pada workflow ini.

**Satu langkah berikutnya** — tunggu `APPROVE STAGE 1` dari Doni untuk scope ini, kemudian rekam persetujuannya dan ambil baseline Stage 1. Agent penerus membaca [indeks](../README.md), rencana ini, roadmap Stage 1, header `ColorSensor`, `HardwareConfig`, `ColorReading`, `platformio.ini`, `wokwi.toml`, smoke 02/03, test native, dan source chip terkait. Izin implementasi tidak mencakup flashing atau bench. Pekerjaan berhenti pada Stage 1.
