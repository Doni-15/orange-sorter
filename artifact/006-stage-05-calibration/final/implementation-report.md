# Stage 5A — Implementasi kalibrasi sensor dan verifikasi lokal

> Snapshot laporan implementasi sebelum acceptance. Status terbaru dan bukti pengarsipan tercatat pada [README final](README.md) dan [catatan gate](../007-acceptance-and-archive.md).

12 Desember 2026 WIB · Codex · **READY FOR REVIEW / PARTIAL**. Doni memberi **APPROVE STAGE 5A**. Stage 5B **PENDING_PHYSICAL_VALIDATION** dan Stage 6 **NOT STARTED**. [Rencana yang diterima](../001-plan.md) · [Matriks aktual](../005-verification-results.md) · [Source lengkap untuk review](../006-source-review.md)

Baseline working tree `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`. Perubahan lokal Stage 1–4, assembly dan dokumen dikunci sesuai baseline. Stage 1–4 tetap LOCAL ACCEPTED / PARTIAL, Wokwi Assembly STATIC ACCEPTED dan Visual Refinement ACCEPTED. Pengarsipan Stage 5A menunggu acceptance Doni sesuai STD-ARTIFACT-01.

## Implementasi dan batas

- `ColorSensor::readAveraged()` memakai hitungan standar sepuluh, jendela waktu turunan dari ATIME, pemeriksaan konfigurasi aktif, AEN off/on dan AVALID rendah sebelum re-arm serta tinggi saat baca. Empat word memperoleh satu identitas konversi pada model native. Batch gagal bila batas eksklusi konversi berikutnya terlewat, ada error transport, clipping atau cleanup gagal. Hardware yang menahan AVALID tinggi akan ditolak. Freshness dan koherensi RGBC fisik menunggu pengukuran 5B. [Datasheet TCS3472](https://look.ams-osram.com/m/7ec5bcc3e40679be/original/TCS3472-DS000390.pdf)
- Semua kanal diperiksa sebelum akumulasi. Limit aktif nominal 21.504 count dan tetap turunan dari ATIME yang diprogram. Representasi data raw dan averaged tetap `ColorReading` dalam count, dengan uptime sampel terakhir untuk averaged. Stage 1 raw mempertahankan pemeriksaan Clear dan batasan temporal lama.
- `calibrateColor()` menilai referensi putih/hitam yang eksplisit dan cocok dengan exposure aktif. Output optik unitless terpisah. Span positif minimum satu count diterima secara matematis. Noise, headroom dan pemilihan referensi fisik menjadi gate 5B. Tidak ada praproses RF atau ambang kematangan yang ditetapkan.
- `SizeSensor::readSize(profile, out)` memakai lima ping dengan jeda minimum 61 ms sejak masuk batch dan sejak ping sebelumnya selesai. Setiap echo harus lulus raw dan rentang nominal sensor. Minimal tiga echo harus berada dalam jendela chamber, termasuk saat pencilan terbelah antara dua sisi jendela. Median diterjemahkan ke mm memakai persamaan EC-01 dengan validasi finite, window, denominator dan representabilitas. Overload tanpa profil menolak sebelum ping sampai profil fisik disetujui.
- Software membatasi color batch pada deadline 2.000 ms dan size batch 500 ms. Color dapat mencapai sekitar 2.350 ms sebelum overhead/jitter bila operasi dan cleanup menyelesaikan timeout Wire bawaan; syaratnya bus tanpa kontensi. Size menyisakan budget raw sebelum ping baru. Pemanggil raw tetap memiliki kewajiban interval setelah batch. Jadwal task dan timing perangkat nyata menunggu uji integrasi dan bench.
- Serial smoke 03/04 menyediakan perintah batch yang eksplisit. Smoke 03 mengeluarkan average serta waktu. Smoke 04 menerima kandidat profil per permintaan, mengeluarkan parameter dan hasil, lalu melanjutkan raw 500 ms setelah batch. Trace I²C/ECHO eksternal tetap diperlukan untuk sampel individual pada 5B. Fixture, driver dan fungsi matematika tidak mengaktifkan sorting otomatis. [Instruksi fixture](../../../code_hardware/docs/09-testing.md)

## File dan pemilik definisi

| File atau kelompok | Perubahan |
|---|---|
| `code_hardware/src/hardware/ColorSensor.cpp`, `include/hardware/ColorSensor.hpp` | Implementasi batch dan pengosongan output saat gagal. Register, gain encoding dan margin langkah sensor dimiliki driver. API dan enum lama dipertahankan. |
| `code_hardware/src/hardware/SizeSensor.cpp`, `include/hardware/SizeSensor.hpp` | Akuisisi batch, fail-stop, validasi mayoritas jendela, median dan overload profil eksplisit yang disetujui. Raw driver tetap. |
| `code_hardware/src/hardware/detail/SamplingTime.hpp` | Clock modular dan satu delay yang yield dengan sisa tunggu mikrodetik terbatas. |
| `code_hardware/include/calibration/{ColorCalibration,Ec01Diameter}.hpp`, `src/calibration/{ColorCalibration,Ec01Diameter}.cpp` | Pure math dan pemeriksaan input. Data profil diinjeksi oleh caller. |
| `code_hardware/include/config/{HardwareConfig,SystemConfig}.hpp` | `HardwareConfig` mempertahankan setting aktif dan memiliki rumus headroom digital yang dipakai driver serta helper kalibrasi. Tambahan rated upper sensor nominal 4000 mm. `SystemConfig` memiliki jumlah 10/5, idle antar-ping serta deadline batch. GPIO tetap di `Pins.hpp`. |
| `code_hardware/test/native/test_calibration/{test_main.cpp,math_tests.hpp,TcsExposureModel.hpp}`, `test/native/support/{Arduino,Wire}.h` | Tes skenario, fault, clock, motionless fixture dan model register dengan frame ID. Antrean I²C lama dan kontrak test double tetap berlaku. |
| `code_hardware/platformio.ini`, `test/hardware/smoke_03_tcs34725.cpp`, `test/hardware/smoke_04_hcsr04.cpp` | Penautan source baru untuk native dan smoke 04, perintah batch eksplisit untuk fixture sensor. Versi dependency dan target produksi tetap. |
| `code_hardware/docs/{06-firmware-contracts,09-testing,11-requirements-traceability}.md`, `artifact/README.md`, dokumen Stage 5 dan evidence | Kontrak, perintah, pelacakan status, bukti eksekusi dan source review. |

BOM 19/19, pin, topologi 27 koneksi, desain EC-01, model data, OpenGL, driver OLED/servo, arsip assembly final dan protokol serta lima templat 5B dipertahankan. Tidak ada flash atau run fisik.

## Bukti pengujian

Command PlatformIO dari `code_hardware/` menggunakan `PLATFORMIO_SETTING_ENABLE_TELEMETRY=no PLATFORMIO_SETTING_CHECK_PLATFORMIO_INTERVAL=0`. Cari nama tes dan status aktual di [output terpilih](../evidence/verification-output.txt).

| Domain | Command dan hasil aktual |
|---|---|
| Baseline native | `pio test -e native` sebelum edit source, exit 0, 59/59. |
| TDD RED awal | Link native `ColorSensor.cpp`, `SizeSensor.cpp`, `test_main.cpp`, stub linkable sementara dan Unity dengan `g++ -std=c++17 -Wall -Wextra -Werror -Iinclude -Itest/native/support -I.pio/libdeps/native/Unity/src`. Executable RED exit 23, 23 assertion gagal. |
| RED perbaikan outlier | `pio test -e native -f native/test_calibration` mereproduksi median palsu dengan assertion `Expected 3 Was 0` sebelum majority guard, exit 1. Review independen menemukan bahwa pencilan di kedua sisi dapat menyisakan median di dalam jendela. Tes baru menguji semua 21 partisi jumlah pencilan di kedua sisi, termasuk tiga atau empat outlier. |
| Native akhir | `pio test -e native`, exit 0, **85/85** termasuk 59 baseline dan 26 Stage 5A. Jalur risiko meliputi 120 urutan echo, fault lintas posisi, masing-masing 4096 properti RGBC/EC-01 deterministik, dan 1.000 iterasi batch sukses/gagal tiap sensor. |
| Build ESP32 | `pio run -e esp32doit-devkit-v1 -e smoke_02_i2c_scan -e smoke_03_tcs34725 -e smoke_04_hcsr04 -e smoke_05_oled -e smoke_06_servo_s1 -e smoke_07_servo_s2`, baseline dan akhir exit 0, masing-masing **7/7**. Simbol ELF mengonfirmasi jalur batch di smoke 03/04, tanpa aktivasi jalur itu di ELF produksi. |
| Mutation dan ATIME | Jalankan `python artifact/006-stage-05-calibration/evidence/replay_mutations.py` dari root. Exit 0, kontrol 26 tes lulus, **13/13 varian** gagal pada assertion, dan hash input tetap. Build diagnostik dengan ATIME 0xF0 melewati uji driver clipping 16.383/16.384 di direktori sementara. [Output](../evidence/mutation-output.txt) · [Skrip](../evidence/replay_mutations.py) |
| Sanitizer dan diagnostics | Kompilasi Unity dan suite dengan `-fsanitize=address,undefined`, `g++ -std=c++17 -O1 -g -Wall -Wextra -Werror -Wshadow -fno-omit-frame-pointer -no-pie`, lalu `ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1` saat menjalankan binary. Exit 0, 26/26. `g++ -O2 -fstack-usage` melaporkan frame statis native 144 byte untuk batch warna dan 96 byte untuk batch ukuran berprofil, per fungsi, sebelum menghitung call chain. Angka tidak mengukur stack runtime ESP32. |
| Statis Wokwi dan scope | Dari `code_hardware/`: `wokwi-cli lint .` exit 0 dengan dua spare warning dan tiga info tipe part. `python scripts/check_wokwi_assembly.py` exit 0 untuk 27 koneksi. `git diff --check`, hash file terlindungi, penautan ELF dan keterlacakan diperiksa. [Output statis](../evidence/static-output.txt) |
| Runtime Wokwi | **NOT RUN**. CLI 0.29.1 tersedia, token tidak tersedia pada pemeriksaan ini. |
| OpenGL | **NOT RUN** sebagai simulasi. Konfigurasi dan source dipakai sebagai referensi statis EC-01. |
| Bench dan dataset | **PENDING_PHYSICAL_VALIDATION**. Tidak ada pergerakan, flashing, atau data empiris. |

Review independen read-only via `requesting-code-review` juga meminta interval diukur sejak ECHO selesai. Model kini mencatat selesai polling dan mutasi 1 µs lebih awal gagal. Output smoke merekam parameter kandidat, elapsed warna diukur sebelum cetak, dan skenario cleanup mencakup readback mismatch, peer ACK, deadline cleanup serta reinit pada model yang sama. Eksekusi manual Superpowers memakai TDD, systematic-debugging saat menelusuri fixture dan assertion yang menyimpang, serta verification-before-completion. Bukti mutasi yang sah berasal dari kontrol akhir dengan input dan jumlah tes yang konsisten.

## Handoff

Tunggu review Doni atas [source lengkap](../006-source-review.md), [hasil aktual](../005-verification-results.md) dan keputusan acceptance Stage 5A. Jangan mempromosikan status Stage 5 ke fully verified. Pembuktian AEN/AVALID dan margin waktu, validitas profil chamber pada echo kosong, repeatability, power, endpoint/settling fisik dan dataset tetap mengikuti [protokol Stage 5B](../003-empirical-protocol.md) setelah izin terpisah. Penentuan threshold bisnis, RF dan integrasi berada pada tahap pemiliknya.
