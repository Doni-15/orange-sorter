# Stage 1 — Focused code quality review

12 Desember 2026, 00:08 WIB. Codex. Review read-only terhadap source dan konfigurasi. Stage 1 diterima secara provisional oleh Doni dan berstatus `PARTIAL`. Temuan terkonfirmasi berada pada shim pengujian. Tidak ditemukan defect driver pada penggunaan Stage 1 yang diperiksa.

Baseline `master` di `89e05c1a25a2f7be879b9d2321c39224c37d5be2`. Working tree memuat perubahan Stage 1 dari siklus sebelumnya. Review hanya menambah dokumen ini dan memperbarui indeks. [Keputusan Stage 1](002-reconciliation-and-plan.md) · [Laporan implementasi](003-implementation-report.md)

Skill `using-superpowers`, `requesting-code-review` dan `verification-before-completion` diterapkan manual untuk pemeriksaan terfokus dan pembuktian temuan. Sumber ditelusuri dari `platformio.ini`, map build smoke 03, header versi Arduino dan source paket terpasang. Map menunjukkan `Wire.cpp.o` dan backend `esp32-hal-i2c-ng.c.o`. Versi Arduino-ESP32 adalah 3.3.12, paket PlatformIO `4.30312.261116`.

## Temuan

1. **Defect terkonfirmasi pada tes · Sedang. Shim meloloskan hilangnya repeated start.** `code_hardware/test/native/support/Wire.h:50–65` meninggalkan `transmitting_` tetap aktif saat `endTransmission(false)` dan `requestFrom()` hanya memeriksa `transmitting_`. Varian yang dikompilasi lewat stdin tanpa panggilan `endTransmission(false)` di `code_hardware/src/hardware/ColorSensor.cpp:80` tetap lulus 10/10. Pada Wire 3.3.12, panggilan itu mengaktifkan `nonStop`. Tanpanya `requestFrom()` memilih `i2cRead()` dan command pemilihan register yang diantrekan tidak dikirim. **Minimum:** shim harus menandai repeated start sebagai status terpisah dan menegakkannya untuk skenario combined read. Gunakan varian tanpa repeated start sebagai pengecekan bahwa tes dapat menangkap regresi. [Shim](../../code_hardware/test/native/support/Wire.h#L50) · [Driver](../../code_hardware/src/hardware/ColorSensor.cpp#L74)
2. **Risiko potensial · Sedang jika ada lebih dari satu task I²C.** Di paket Wire, `requestFrom()` melepas mutex sebelum mengembalikan jumlah byte (`Wire.cpp:542–547`). `read()` mengakses buffer RX bersama tanpa mutex (`Wire.cpp:580–589`). Task kedua dapat mengganti buffer di antara sukses `requestFrom()` dan konsumsi byte di `ColorSensor.cpp:80–88`. Dampaknya dapat berupa `ReadFailed` atau word dari transaksi lain yang lolos sebagai valid. Stage 1 smoke mengakses I²C dari satu task. **Minimum:** integrasi memakai satu task pemilik I²C atau menyerialkan transaksi sampai semua byte dikonsumsi menggunakan mekanisme yang sudah tersedia. Pertahankan pengelolaan siklus hidup `Wire` pada pemilik yang sama. [Driver](../../code_hardware/src/hardware/ColorSensor.cpp#L80) · [Harness Stage 1](../../code_hardware/test/hardware/smoke_03_tcs34725.cpp#L39)
3. **Risiko potensial · Rendah jika inisialisasi bus berubah.** Jika master sudah aktif, `Wire.begin()` kembali sukses sebelum menerapkan pin dan clock yang dikirim (`Wire.cpp:299–311`, `ColorSensor.cpp:104–109`). Ini menjaga perangkat lain pada bus yang benar dan mempertahankan konfigurasi lama bila pemilik pertama keliru. **Minimum:** inisialisasi bus pertama memakai `Pins.hpp` dan `HardwareConfig.hpp`; dokumentasikan prasyarat tersebut saat integrasi. [Driver](../../code_hardware/src/hardware/ColorSensor.cpp#L104)
4. **Perbaikan opsional · Rendah.** `test_color_sensor/test_main.cpp:110–119,170–199` sudah mencakup gagal tulis ATIME, register pointer pendek, dan RX pendek pada STATUS serta tiap word. Belum ada kasus tulis AEN gagal pada langkah terakhir, atau RX melaporkan jumlah penuh lalu `read()` menghasilkan `-1`. Tambahkan injeksi terfokus bila shim diperkuat. Untuk bukti koeksistensi runtime, cek ACK perangkat fixture kedua setelah gagal baca dan sesudah init ulang Stage 1. Smoke 02 hanya scan dan smoke 08 memakai driver Adafruit pada target yang terpisah. [Tes driver](../../code_hardware/test/native/test_color_sensor/test_main.cpp#L110) · [Smoke 08](../../code_hardware/test/hardware/smoke_08_integrated.cpp#L155)

## Pemeriksaan scope dan kontrak

- `HardwareConfig.hpp:34–37` menetapkan satu ATIME. Nilai 50,4 ms ada pada komentar dan dokumentasi. `ColorSensor.cpp:51–57,129–131` menggunakan sumber yang sama untuk menghitung ambang 21.504 dan menulis register. Angka eksplisit pada tes berfungsi sebagai ekspektasi independen. Konfigurasi Adafruit pada smoke 08 adalah fixture terpisah. Tidak ditemukan duplikasi konfigurasi aktif Stage 1.
- Cleanup pada master terinisialisasi diperiksa terhadap `Wire.cpp:412–475,482–547,580–589` dan `esp32-hal-i2c-ng.c:237–292,341–389`. Jalur probe dan register write melepas mutex pada STOP termasuk setelah error HAL. Register pointer pendek tetap memanggil STOP. Combined read mereset indeks/panjang RX, melepas kedua mutex setelah error dan mengembalikan nol byte dari backend pada kegagalan. Return `read() < 0` terjadi setelah tahap Wire sudah melepas mutex. Return awal `endTransmission(false)` untuk state internal slave atau TX buffer nol berada di luar state master terinisialisasi. Re-init software tidak menjamin pemulihan jalur yang secara fisik macet.
- Header `ColorSensor.hpp:33–41`, kontrak `06-firmware-contracts.md:51`, dan `ColorSensor.cpp:138–169` konsisten. Ready adalah init plus ACK. AVALID diperiksa terpisah. Semua error mengosongkan hasil, dan empat word dapat melewati batas konversi. Init ulang memprogram sensor kembali tanpa mereset bus yang aktif.
- Sepuluh tes driver menguji init, input salah, waktu tunggu, endian, validitas, waktu, batas clipping dan kegagalan transport. Empat tes kontrak mengunci GPIO, alamat I²C/geometri EC-01, mapping Blynk, enum dan default model. Shim sengaja menggunakan expected byte dan respons independen, dengan celah pemodelan repeated start yang didokumentasikan di atas. Tidak ada perubahan pada 19 jenis barang, pin, dependency, geometri atau arsitektur.

## Bukti dan handoff

Kompilasi host dari `code_hardware/` menggunakan Unity yang sudah terpasang dan output ke direktori sementara. Fixture varian dialirkan ke compiler, sehingga file source repo tidak diedit.

```bash
review_tmp=$(mktemp -d /tmp/orange-stage1-review.XXXXXX)
unity_dir=.pio/libdeps/native/Unity/src
gcc -I"$unity_dir" -c "$unity_dir/unity.c" -o "$review_tmp/unity.o"
for suite in test_color_sensor test_models_compile; do
    g++ -std=c++17 -Wall -Wextra -Iinclude -Itest/native/support -I"$unity_dir" \
        src/hardware/ColorSensor.cpp "test/native/$suite/test_main.cpp" \
        "$review_tmp/unity.o" -o "$review_tmp/$suite"
    "$review_tmp/$suite"
done
sed 's/Wire.endTransmission(false) != kWireOk || Wire.requestFrom/Wire.requestFrom/' src/hardware/ColorSensor.cpp |
    g++ -std=c++17 -Wall -Wextra -Iinclude -Itest/native/support -I"$unity_dir" \
        -x c++ - -x none test/native/test_color_sensor/test_main.cpp \
        "$review_tmp/unity.o" -o "$review_tmp/test_without_repeated_start"
"$review_tmp/test_without_repeated_start"
```

Kedua suite source aktual exit 0, 14/14. Varian exit 0, 10/10, membuktikan celah shim. `git diff --check` exit 0. Firmware build, Wokwi runtime dan bench tidak dijalankan ulang dalam review ini. Bukti historis berada pada laporan implementasi.

Usulan pekerjaan berikutnya adalah koreksi kecil shim repeated start setelah persetujuan Doni. Baca temuan pertama, `test/native/support/Wire.h` dan `ColorSensor.cpp` sebelum mulai. Stage 2 tetap menunggu keputusan terpisah.
