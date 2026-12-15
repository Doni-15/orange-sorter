# Stage 2 — Rencana implementasi driver jarak HC-SR04

**Status `AWAITING_APPROVAL`** · 12 Desember 2026, 00:28 WIB · Codex

> Setelah persetujuan eksplisit, eksekusi dengan Superpowers `executing-plans` dan `test-driven-development`. Checklist di bawah mengikuti SOP artifact lokal. Dasar rencana adalah [roadmap Stage 2/5](../../code_hardware/docs/10-development-roadmap.md#stage-2--low-level-size-sensor-driver-hc-sr04), [kontrak firmware](../../code_hardware/docs/06-firmware-contracts.md), [PROJECT_BASELINE.md](../../PROJECT_BASELINE.md), dan [Soal PAS](<../../1. Soal-Proyek-Akhir-Semester-Penyortir-Jeruk-Berbasis-Cloud-FASILKOMTI-USU.docx>) bagian B serta C Tahap 3.

**Tujuan.** Satu pembacaan jarak mentah dalam mm melalui `SizeSensor::readDistanceMm(float&)` dengan trigger terukur, timeout terbatas dan kegagalan yang mengosongkan output. Driver menggunakan Arduino-ESP32 3.3.12 pada PlatformIO `espressif32@8.0.0`. Smoke 04 memanggil driver yang sama.

## Kondisi aktual dan batas pekerjaan

Branch `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`. Working tree sudah memuat implementasi, remediasi dan sinkronisasi dokumentasi Stage 1. [Penerimaan lokal Stage 1](../001-stage-01-color-sensor/006-local-acceptance.md)

- [SizeSensor.hpp](../../code_hardware/include/hardware/SizeSensor.hpp#L29) mendeklarasikan `begin()`, `readDistanceMm(float&)`, `readSize(SizeReading&)`, dan enum error. Implementasi driver produksi belum ada. [Smoke 04 saat ini](../../code_hardware/test/hardware/smoke_04_hcsr04.cpp#L34) melakukan GPIO, timing dan konversinya sendiri. Pesan divider lama dan klaim startup terverifikasi pada harness perlu diselaraskan saat integrasi.
- Stage 2 hanya memberi jarak transduser ke permukaan. `readSize()` tetap deklarasi hingga Stage 5, sebagaimana penggunaan dalam roadmap kalibrasi. [SizeReading.hpp](../../code_hardware/include/models/SizeReading.hpp) tetap menyimpan jarak, estimasi diameter, validitas dan uptime untuk pengukuran yang sudah diproses. [FruitMeasurement.hpp](../../code_hardware/include/models/FruitMeasurement.hpp) mengandalkan `size.valid`, sehingga Stage 2 memakai output skalar dan tidak menghasilkan `SizeReading` yang menandai diameter valid.
- Median, kalibrasi fisik EC-01, rumus diameter, presence detection, klasifikasi, AI, aktuator, FSM, Blynk dan Stage 3 berada di luar scope. Soal PAS Tahap 3 tetap meminta uji minimal sembilan buah dengan diameter/ukuran terukur, kategori dan analisis keputusan sortir. Bukti jarak mentah hanya menutup fondasi akuisisi.
- Driver TCS34725, API dan enum yang sudah ada, nilai GPIO dan konstanta aktif, BOM 19 barang, divider fisik, dependency, serta geometri/perilaku OpenGL dipertahankan. Wokwi dan GPIO 5 saat cold boot masih perlu diverifikasi. Build lokal hanya memenuhi bagian build dari prasyarat roadmap.

## Pendekatan dan kontrak yang diusulkan

Pada paket terpasang Arduino-ESP32 **3.3.12** (`4.30312.261116`), `cores/esp32/wiring_pulse.c:22–45` memakai satu waktu awal untuk menunggu pulsa sebelumnya berakhir, tepi naik baru dan tepi turun. Fungsi melakukan busy polling dan mengembalikan 0 saat timeout. Peta link smoke 04 menunjukkan `pulseIn` berasal dari `wiring_pulse.c.o`. `pulseInLong()` meneruskan panggilan yang sama. Polling kustom menambah duplikasi. Capture melalui interrupt/RMT dapat dipertimbangkan kemudian jika pengukuran membuktikan anggaran waktu FSM tidak tercapai.

Pilih sekali `pulseIn(ECHO, HIGH, timeoutUs)` per pembacaan. Budget nominal per panggilan sekitar **30,012 ms** dari timeout 30.000 µs ditambah LOW 2 µs dan HIGH 10 µs, dengan overhead GPIO/polling dan kemungkinan jitter akibat preemption. Pemeriksaan deadline inti berlangsung di loop tunggu. Validasi wall-clock dan pulsa fisik tetap diperlukan. FSM mendatang harus mengalokasikan waktu untuk satu panggilan sinkron dan menjadwalkan jeda antarping. Hindari mengalikan timeout melalui retry atau loop median dalam satu tick.

1. `begin()` melakukan `pinMode(TRIG, OUTPUT)`, segera menulis LOW, lalu `pinMode(ECHO, INPUT)`. Tandai inisialisasi lokal selesai. Pada core terpasang `digitalWrite()` memerlukan pin yang sudah terdaftar sebagai GPIO (`cores/esp32/esp32-hal-gpio.c:172–186`). Verifikasi LOW berlaku setelah setup. Perilaku strapping sebelum setup diuji terpisah di bench.
2. `readDistanceMm(float&)` mengosongkan output ke `0.0f` sejak masuk. Jika belum diinisialisasi, kembalikan `NotInitialized` tanpa menyentuh GPIO. Jalankan LOW → tunggu 2 µs → HIGH → tunggu lebar dari config → LOW → satu panggilan `pulseIn`.
3. Durasi 0 menghasilkan `EchoTimeout`, durasi positif **di atas** timeout menghasilkan `OutOfRange` sebagai guard defensif, dan jarak **di bawah** dead zone menghasilkan `BelowDeadZone`. Untuk pembacaan valid gunakan `float(echoUs) × kSpeedOfSoundMmPerUs / 2`, tulis output dan kembalikan `Ok`. Batas atas mentah diturunkan dari timeout karena config tidak memiliki batas jarak atas terpisah. Durasi 30.000 µs yang dikembalikan sebagai pulsa lengkap berada di batas inklusif 5.145 mm nominal. Jangkauan akustik aktual memerlukan bukti bench. Pulsa yang masih menunggu tepi saat melewati budget lazimnya menjadi `EchoTimeout`. Setelah init, setiap hasil baca mempertahankan TRIG idle LOW dan setiap pembacaan gagal dapat diikuti percobaan baru tanpa init ulang.

| Parameter | Pemilik definisi aktif dan penggunaan |
|---|---|
| TRIG 5, ECHO 18 | [Pins.hpp](../../code_hardware/include/config/Pins.hpp#L29), terkunci. |
| HIGH 10 µs, timeout 30.000 µs, 0,343 mm/µs, dead zone 20 mm | [HardwareConfig.hpp](../../code_hardware/include/config/HardwareConfig.hpp#L39), dipakai langsung dari konstanta yang ada. Kecepatan suara nominal. |
| LOW 2 µs | Saat ini di smoke 04. Pindahkan timing lokal trigger ini ke konstanta privat bernama dan bersatuan di driver saat harness beralih. Smoke 08 tetap fixture terpisah. |
| Faktor ½ dan batas atas 5.145 mm | Waktu pulang-pergi menjelaskan pembagian dua. Batas atas merupakan hasil konversi timeout, tanpa nilai config jarak kedua. |
| 115200 baud, interval smoke 500 ms, median lima sampel | [SystemConfig.hpp](../../code_hardware/include/config/SystemConfig.hpp) memiliki baud dan jumlah sampel nominal. Smoke 04 memiliki interval demo 500 ms. Median ditunda ke Stage 5. |

## Pengerjaan dan penerimaan

| File yang akan terdampak | Pekerjaan setelah persetujuan |
|---|---|
| `code_hardware/src/hardware/SizeSensor.cpp` baru, `include/hardware/SizeSensor.hpp` | Implementasikan dua metode raw. Perbarui komentar publik untuk error, budget sinkron, output kosong, dan `readSize()` Stage 5. |
| `code_hardware/test/native/support/Arduino.h`, `test/native/test_size_sensor/test_main.cpp` baru | Perluas shim native yang ada untuk GPIO dan waktu ECHO, lalu uji driver yang sama dengan target ESP32. |
| `code_hardware/platformio.ini`, `test/hardware/smoke_04_hcsr04.cpp` | Tambahkan file driver ke filter native dan smoke 04 sambil mempertahankan filter Stage 1. Smoke 04 memanggil `begin()` dan `readDistanceMm()`, mencetak mm valid atau kode error dan mempertahankan cadence 500 ms. Wiring log merujuk baseline. |
| `code_hardware/docs/06-firmware-contracts.md`, `docs/09-testing.md` | Selaraskan semantik raw, status smoke 04 dan batas bukti. Pertahankan roadmap dan `SizeReading.hpp`. |

- [ ] Ambil baseline `pio test -e native` dan `pio run -e smoke_04_hcsr04` sebelum perubahan. Tuliskan tes perilaku di `native/test_size_sensor`. RED harus berupa kegagalan assertion, bukan linker error dari metode yang sedang disiapkan. Terapkan driver minimal dan jalankan `pio test -e native -f native/test_size_sensor` sampai GREEN.
- [ ] Shim memeriksa mode pin, urutan trigger dan level pada saat `pulseIn` dipanggil, argumen ECHO/HIGH/30.000 µs, dan mencatat waktu virtual. Gunakan skenario ECHO sederhana dengan satu budget untuk ketiga fase, termasuk ECHO tetap LOW atau HIGH dan pulsa yang baru selesai melewati gabungan budget. Ekspektasi jarak berasal dari angka referensi independen. Injeksi respons di atas budget hanya untuk menguji guard defensif. Pertahankan perilaku waktu dan Wire yang dipakai 16 tes lama. Jalankan satu mutasi terarah di file sementara, misalnya hilangkan LOW penutup, dan buktikan tes urutan trigger gagal.
- [ ] Acceptance native mencakup sebelum init, mode dan urutan GPIO, idle LOW, jeda 2 µs, HIGH 10 µs, satu panggilan `pulseIn` dengan timeout 30.000 µs, dan konversi 1.000 µs → 171,5 mm. Uji 0 → `EchoTimeout`, 116 µs → `BelowDeadZone`, 117 µs → `Ok` (~20,0655 mm), 30.000 µs yang dilaporkan lengkap → `Ok`, dan injeksi 30.001 µs → `OutOfRange`. Tandai jarak lama nonzero lalu cek output nol pada setiap error. Jalankan gagal → sukses tanpa `begin()` ulang dan pastikan TRIG kembali LOW.
- [ ] Jalankan `pio test -e native` untuk tes baru dan semua 16 tes lama. Build `pio run -e esp32doit-devkit-v1 -e smoke_04_hcsr04 -e smoke_03_tcs34725`. Ikat bukti build smoke 04 pada `SizeSensor.cpp` yang baru. Uji Wokwi bila tersedia memakai fixture sementara dan ELF/BIN smoke 04, dengan satu jarak diketahui serta ECHO terputus dan recovery. Fixture mempunyai divider historis dan hanya memberi bukti digital. Bench terpisah memeriksa divider fisik 1,2 kΩ/2 kΩ, common ground, GPIO 5 saat cold boot, lebar TRIG, timeout, dan jarak mentah terhadap target referensi. Diperlukan izin bench/flashing tersendiri.
- [ ] Tinjau diff terfokus, pertahankan perubahan Stage 1 dan Doni. Bila perlu rollback, batasi pembalikan pada hunk Stage 2 setelah meninjau diff. Pengujian Wokwi dan bench dilaporkan secara terpisah dari hasil native/build.

## Bukti perencanaan dan handoff

Skill `using-superpowers` dan `writing-plans` digunakan manual. Source prioritas, kontrak aplikasi, Soal PAS termasuk tabel, diagram fixture, source GPIO dan pulse timing terpasang, serta laporan Stage 1 dicocokkan dengan working tree. Dari `code_hardware/`, `pio test -e native` lulus 16/16 dan `pio run -e smoke_04_hcsr04` lulus build, keduanya exit 0, dengan telemetri dan pemeriksaan update PlatformIO dinonaktifkan untuk proses tersebut. Build baseline menampilkan warning unused variable dari dependency servo yang sudah terpin. Wokwi runtime `NOT RUN`. GPIO 5 cold boot dan bench `PENDING_PHYSICAL_VALIDATION`.

Perencanaan ini hanya mengubah artifact. Langkah berikutnya adalah implementasi Stage 2 setelah **`APPROVE STAGE 2`**. Baca rencana ini, baseline, kontrak dan paket terpasang sebelum memulai. Prioritaskan verifikasi lokal, dan perlakukan kriteria runtime serta fisik sebagai pending selama bukti belum tersedia.
