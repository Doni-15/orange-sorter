# Stage 1 — Implementasi raw TCS34725 dan verifikasi

12 Desember 2026, WIB. Codex. Status **`PARTIAL`**. Driver diimplementasikan, seluruh native test dan tiga target build lulus, Wokwi runtime serta bench masih terbuka.

Baseline awal `Doni-15/orange-sorter`, branch `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`, diff tracked kosong. File lokal yang sudah ada seperti `AGENTS.md`, vendor skills, dan laporan sebelumnya dipertahankan. Pada akhir pekerjaan HEAD dan index Git tetap sama. Perubahan berada di working tree, termasuk file driver dan tes baru. [Persetujuan dan rekonsiliasi](002-reconciliation-and-plan.md) · [Rencana historis](001-plan.md) · [Bootstrap](../000-bootstrap/001-bootstrap-report.md)

## Scope, keputusan dan pemilik konstanta

- `begin()` memeriksa ACK, ID dan hasil tulis register sebelum menyatakan init berhasil. `isReady()` memeriksa init dan ACK. `readRaw()` memeriksa AVALID, membaca empat word little-endian C/R/G/B, lalu mengisi hasil valid dengan uptime `millis()`. Kegagalan transfer membersihkan hasil dan memerlukan init ulang. AVALID rendah dan clipping juga membersihkan hasil, dengan konfigurasi bus/sensor tetap tersedia untuk retry.
- Transport memakai Wire langsung dengan repeated start. Pilihan implementasinya memakai command auto-increment untuk masing-masing transaksi **dua byte** agar low dan high dibaca dari register berurutan. Keempat transaksi dapat melintasi batas konversi. AVALID menunjukkan konversi telah terjadi dan beberapa panggilan dapat membaca exposure yang sama. Sampling multi-exposure tetap pada Stage 5. [Datasheet ams OSRAM §I²C dan register](https://look.ams-osram.com/m/7ec5bcc3e40679be/original/TCS3472-DS000390.pdf#page=20)
- Ambang clipping digital Clear dihitung dari `min(60000, 65535, (256 − ATIME) × 1024)` dengan sumber ATIME yang juga ditulis saat init. Untuk `0xEB` hasilnya **21504 count**. Nilai yang lolos guard masih memerlukan evaluasi saturasi analog dan optik di ruang ukur.

| Konstanta | Definisi aktif dan pemakai | Status |
|---|---|---|
| GPIO SDA 21 dan SCL 22 | `Pins.hpp` → driver dan harness bus | LOCKED |
| 100000 Hz dan alamat `0x29` | `HardwareConfig.hpp` → driver dan harness bus | LOCKED |
| ATIME `0xEB`, gain 4× | `HardwareConfig.hpp` → driver. 50,4 ms adalah exposure nominal hasil hitung. | CALIBRATION_REQUIRED |
| Guard 60000 count, ADC max 65535 count | `HardwareConfig.hpp` → driver untuk clipping digital yang diturunkan | Guard NOMINAL, ADC max batas representasi |
| ID `0x44`, register, bit, kode gain dan faktor ADC | Privat di `ColorSensor.cpp`, sesuai datasheet | Kontrak/protokol |
| Warm-up 3000 µs | Privat di `ColorSensor.cpp`, memenuhi minimum 2400 µs sebelum mengaktifkan ADC | NOMINAL |
| Baud Serial dan interval baca | `SystemConfig.hpp` untuk baud 115200, `smoke_03_tcs34725.cpp` untuk cadence harness 1000 ms | Fixture |

Hardware Baseline MVP v1 tetap memuat 19 jenis barang dan REV D-S v1.2 EC-01, GPIO dan kontrak data yang terkunci. Rekonsiliasi menyelaraskan petunjuk perakitan dengan Infinix 45 W pada mode nominal 5 V / 3 A melalui USB-C terminal, divider 1,2 kΩ / 2 kΩ, dan tanpa solder, saklar tambahan atau sekring eksternal sesuai syarat proteksi. OLED/LCD tetap ditunda dari MVP dengan persyaratan PAS tetap tercatat. Diagram, custom chip, konfigurasi runtime Wokwi, geometri/perilaku OpenGL, dependency, main firmware dan fitur setelah Stage 1 tetap di luar perubahan perilaku. [PROJECT_BASELINE.md](../../PROJECT_BASELINE.md)

## File terdampak

| Path di root repository | Perubahan |
|---|---|
| `code_hardware/src/hardware/ColorSensor.cpp` | Implementasi inisialisasi, baca RGBC dan penanganan error |
| `code_hardware/include/hardware/ColorSensor.hpp` | Komentar scope dan semantik. Tanda tangan API dan enum tetap. |
| `code_hardware/include/config/HardwareConfig.hpp` | Definisi nominal ATIME menggantikan konstanta bulat 50 ms yang tanpa pemakai |
| `code_hardware/include/config/Pins.hpp`, `code_hardware/include/hardware/SizeSensor.hpp` | Rujukan divider di komentar. Deklarasi GPIO dan API HC-SR04 identik. |
| `code_hardware/platformio.ini` | Filter native dan smoke 03 mengompilasi driver yang sama |
| `code_hardware/test/hardware/smoke_03_tcs34725.cpp` | Memanggil driver Stage 1 dan mencetak RGBC, uptime atau status error |
| `code_hardware/test/native/test_color_sensor/test_main.cpp` | Sepuluh tes perilaku Unity, termasuk transfer pendek pada STATUS dan semua word |
| `code_hardware/test/native/support/Arduino.h`, `code_hardware/test/native/support/Wire.h` | Shim waktu dan pertukaran I²C, terbatas pada build native |
| `PROJECT_BASELINE.md`, `code_hardware/README.md`, `code_hardware/docs/01-getting-started.md`, `03-hardware.md`, `04-wiring.md` | Status persetujuan, rujukan tunggal BOM, serta petunjuk fisik dan proteksi daya |
| `code_hardware/docs/05-wokwi.md`, `06-firmware-contracts.md`, `09-testing.md`, `10-development-roadmap.md`, `11-requirements-traceability.md` | Fixture, error contract, prosedur verifikasi dan keterlacakan Stage 1. Urutan roadmap dan target PAS tetap. |
| `simulasi_opengl/docs/CHANGE-REGISTER.md` | Penanda historis referensi divider lama |
| `artifact/README.md`, `artifact/001-stage-01-color-sensor/002-reconciliation-and-plan.md`, `003-implementation-report.md` | Pemulihan keputusan, status, perubahan dan bukti |

## Bukti verifikasi

Command PlatformIO dijalankan dari `code_hardware/` dengan `PLATFORMIO_SETTING_ENABLE_TELEMETRY=no` dan `PLATFORMIO_SETTING_CHECK_PLATFORMIO_INTERVAL=0`.

| Pengujian | Command aktual | Hasil |
|---|---|---|
| Baseline native sebelum perubahan source | `pio test -e native` | Exit 0, 4/4 |
| Baseline build sebelum perubahan source | `pio run -e esp32doit-devkit-v1 -e smoke_02_i2c_scan -e smoke_03_tcs34725` | Exit 0, 3 target berhasil |
| TDD RED | `pio test -e native -f native/test_color_sensor` | Exit 1 setelah kompilasi. Sepuluh assertion gagal pada implementasi awal. Setelah ekspektasi command auto-increment dipasang, empat assertion transaksi gagal sampai driver diselaraskan. |
| Native akhir | `pio test -e native` | **PASS**, exit 0, 10 tes driver dan 4 tes kontrak |
| Firmware ESP32 | `pio run -e esp32doit-devkit-v1 -e smoke_02_i2c_scan -e smoke_03_tcs34725` | **PASS**, exit 0 untuk command gabungan, termasuk kompilasi `ColorSensor.cpp` |
| Smoke build ESP32 | Command build yang sama | **PASS** untuk masing-masing smoke 02 dan smoke 03. Smoke 03 mengompilasi driver dan menghasilkan firmware ELF/BIN. |
| Wokwi lint | `wokwi-cli lint .` | Exit 0. Tiga info tipe fixture `wokwi-esp32-devkit-v1`, `wokwi-vcc` dan `wokwi-gnd`. |
| Wokwi runtime smoke 02/03 | `wokwi-cli --timeout 8000 --expect-text 'TCS34725 (0x29): DETECTED' .` dan `wokwi-cli --elf .pio/build/smoke_03_tcs34725/firmware.elf --timeout 8000 --expect-text 'RAW RGBC valid' .` | **NOT RUN**. Kedua upaya exit 1 sebelum simulasi karena `WOKWI_CLI_TOKEN` belum tersedia. |
| Fisik | Bench dan flashing | **PENDING_PHYSICAL_VALIDATION**. Perangkat belum tersedia dan izin flashing terpisah. |
| Diff / baseline | `git diff --check` dan pembandingan definisi, manifest dan fixture dengan HEAD | Exit 0. GPIO, enum/API, versi dependencies dan file runtime fixture cocok dengan baseline. |

Build penuh menampilkan warning unused variable dari dependency ESP32Servo yang tetap terpin. Native test membuktikan urutan transaksi yang diharapkan, ID/ACK, handling respons pendek, AVALID, clipping pada 21503/21504, uptime serta re-init setelah kegagalan. Pengujian memakai shim dan build firmware. Bukti sensor fisik, stabilitas I²C/pull-up, noise listrik, timing antar-exposure serta reflektansi jeruk menunggu bench.

Skill lokal Superpowers digunakan secara manual melalui `using-superpowers`, `executing-plans`, `test-driven-development`, `requesting-code-review` dan `verification-before-completion`. Checklist persisten disimpan di Markdown sesuai SOP workspace.

Review independen read-only memeriksa driver terhadap Wire yang tertaut, datasheet dan source chip Wokwi. Tidak ditemukan masalah kritis atau penting. Dua catatan diperbaiki. Tabel kontrak dirapikan, dan native test kini mengukur jeda di antara perintah PON dan AEN.

## Handoff

Selesaikan verifikasi Stage 1 melalui smoke 03 Wokwi ketika akses runtime tersedia, lalu catat hasil bench driver raw saat perangkat dan izin tersedia. Gunakan rencana persetujuan, bagian Wokwi pada `code_hardware/docs/05-wokwi.md`, dan wiring yang dikunci dalam `PROJECT_BASELINE.md`. Stage 2 menunggu keputusan Doni.
