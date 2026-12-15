# Stage 6 — Measurement Acquisition Pipeline

> Laporan historis saat implementasi selesai. Status acceptance ada di [README final](README.md) dan [catatan gate](../006-acceptance-and-archive.md).

12 Desember 2026 WIB · Codex · **READY FOR REVIEW / PARTIAL**. Doni memberi **APPROVE STAGE 6** untuk implementasi lokal. Stage 5B tetap **PENDING_PHYSICAL_VALIDATION** dan Stage 7 **NOT STARTED**. [Rencana disetujui](../001-plan.md) · [Matriks aktual](../004-verification-results.md) · [Source lengkap](../005-source-review.md)

Working tree `master` di `89e05c1a25a2f7be879b9d2321c39224c37d5be2` memuat pekerjaan lokal yang telah diterima. Baseline sebelum perubahan source lulus 85/85 native biasa dan 85/85 ASan/UBSan. Stage 1–4 tetap LOCAL ACCEPTED / PARTIAL, 5A LOCAL ACCEPTED, Wokwi Assembly STATIC ACCEPTED dan Visual Refinement ACCEPTED. [Baseline proyek](../../../PROJECT_BASELINE.md) · [Arsip Stage 5A](../../006-stage-05-calibration/final/README.md)

## Perilaku dan keputusan

- Komponen application-level memanggil callback warna Stage 5A dengan 10 sampel, kemudian ukuran dari lima ping dengan profil eksplisit. Uji integrasi native menghubungkan callback ke driver produksi Stage 5A melalui shim. Driver tetap memiliki sampling, median dan EC-01. Pipeline memakai helper kalibrasi dan pemeriksaan ulang pasangan median–diameter melalui estimator yang sama dengan driver.
- Hasil lengkap menerbitkan averaged count RGBC, median dan diameter mm serta optik unitless terpisah. Frame mentah dan preprocessing model tetap pada kontraknya masing-masing. Tipe `FruitMeasurement` memperoleh `MeasurementProvenance` sebagai field terakhir. Copy, assignment dan transfer ke `SortingRecord` membawa ID dan origin tanpa mengubah signature konsumen. ID percobaan mulai 1, bertambah juga setelah gagal dan wrap dari `UINT32_MAX` ke 1. Nol tetap sentinel. ID sesi hanya mengikat dua pembacaan secara logis.
- Jalur lokal hanya menerima profil berlabel `Synthetic` dan menolak origin lain sebelum sampling. Dalam review ditemukan bahwa referensi profil pinjaman bisa berubah melalui alias dari callback. Tes baru menunjukkan d0 dapat berubah dari 160 ke 170 mm di antara fase. Setelah RED, implementasi mengambil satu salinan profil pada awal attempt, sebelum callback sensor pertama. Reference optik, profil ukuran dan metadata publish kini berasal dari versi yang sama. Ini menambah satu copy fixed-size tanpa alokasi atau perubahan API. Callback/clock tetap harus sinkron dalam satu task pemilik.
- Status asli dari dua driver dan helper optik dipertahankan sebagai nilai opsional. Tahap yang belum berjalan tidak diberi status sukses. Warna gagal menghentikan usaha sebelum tahap ukuran, termasuk bila fault ukuran juga sedang dipasang. Output stale, numerik invalid, timestamp di luar fase atau callback tanpa hasil valid tidak menerbitkan data partial. Setiap kegagalan mengembalikan payload dan provenance default, dengan ID attempt, status yang teramati dan batas waktu yang tersedia. Pipeline tidak mencoba ulang atau menginisialisasi perifer.
- Unit test tambahan dari review memakai profil oblique dengan oracle independen `d0=160 mm, α=60°, d=80 mm → D=120 mm`. ECHO tanpa rising edge dan ECHO tanpa falling edge diuji pada ping pertama dan terakhir. Cleanup I²C yang kembali terlambat diuji baik sesudah readback selesai maupun ketika ENABLE write mengalami NACK. Setelah NACK, attempt berikutnya mengikuti status `NotInitialized` sampai caller melakukan `begin()`.

## Analisis timing dan gate Stage 10

| Besaran | Dasar dan hasil |
|---|---|
| Publication deadline | `finishedAtMs - startedAtMs < 2.500 ms` dengan pengurangan `uint32_t`. Sumber budget adalah `SystemConfig` 2.000 ms warna + 500 ms ukuran. Admission membolehkan mulai warna sampai offset 500 ms dan ukuran sampai offset 2.000 ms. Clock dan kedua timestamp berbagi epoch uptime. Jendela tiap capture inklusif, deadline publikasi eksklusif. |
| Actual blocking duration | Diukur dengan uptime yang sama sampai batas software terakhir sebelum mengembalikan output. Shim mengukur **1.440 ms** pada batch nominal 10 eksposur + 5 ping dan **2.931 ms** ketika scheduling delay sintetis ditambahkan pada cleanup. Status kasus kedua `DeadlineExceeded`, warna `ReadFailed`, ukuran belum dipanggil. Kasus mock juga menolak 2.500/2.501 ms, menerima 2.499 ms, dan merekam call 2.849/2.850/2.851/3.100 ms tanpa menggunakannya pada attempt selanjutnya. Angka ini waktu virtual, bukan pengukuran ESP32. |
| Estimated worst-case envelope | Warna menunggu idle terjadwal 1.126,4 ms sebelum transfer normal. Sesudah budget warna habis, model masih mengizinkan operasi yang sedang berjalan sampai 5 transaksi readRaw serta cleanup dua transaksi. Dengan nominal 50 ms per transfer → 2.350 ms untuk warna. Ditambah admission warna paling lambat 500 ms → **sekitar 2.850 ms + overhead/jitter** untuk jalur tersebut. Bila warna selesai pada waktunya dan ukuran dimulai, model nominal ukuran selesai dalam budget 500 ms. Ini estimasi bersyarat untuk bus tanpa kontensi dan scheduling normal. |
| Peripheral timeouts | Nominal Wire 50 ms per operasi HAL pada framework terpasang. Untuk HC-SR04 satu timeout ECHO 30.000 µs meliputi tiga fase polling. Lima ping menunggu 61 ms idle per ping dan mengeluarkan total budget nominal `5 × (61 + 30,012)` = 455,06 ms sebelum overhead. Init ulang warna berada pada caller dan merupakan operasi terpisah. |
| Scheduling latency | `delay()` dapat memberi giliran CPU sambil tetap menahan caller. Transaksi sinkron yang sudah berjalan tidak dapat dipotong oleh pipeline. Pengukuran memakai resolusi millis dan status diamati ketika kontrol kembali. Scheduling stalls, kontensi atau mutex Wire `portMAX_DELAY` dapat membuat wall time melebihi estimasi. |

Komponen merupakan **bounded blocking** dengan batas software pada boundary pemanggilan. Stage 10 wajib meninjau scheduling dan latency akuisisi fisik sebelum memakai komponen atau mengusulkan jalur non-blocking. Verifikasi ownership I²C dan interlock dipertahankan. Menjadwalkan panggilan di luar `tick()` saja tidak mengubah perilaku sinkron. [Detail hitung dari rencana](../001-plan.md#anggaran-waktu-akuisisi) · [Stage 10 roadmap](../../../code_hardware/docs/10-development-roadmap.md#stage-10--non-blocking-sorting-state-machine)

## File terdampak

| File | Perubahan |
|---|---|
| `code_hardware/include/application/MeasurementAcquisition.hpp`, `src/application/MeasurementAcquisition.cpp` | API callback bertipe, frozen profile, sequence, timing, validasi hasil dan publish atomik. |
| `code_hardware/include/models/FruitMeasurement.hpp` | Tambahan trailing `MeasurementProvenance` dan kontrak sequence. Aggregate defaults lama masih valid. |
| `code_hardware/test/native/test_measurement_acquisition/{test_main.cpp,driver_integration.hpp}` | Strict doubles, 22 fungsi Unity, oracle berbasis profil sintetis, integrasi driver Stage 5A lewat shim, diagnosis native serta tambahan dari review. |
| `code_hardware/platformio.ini` | Native source filter menambahkan satu source aplikasi. Target firmware dan pin versi library tetap. |
| `code_hardware/docs/{06-firmware-contracts,09-testing,11-requirements-traceability}.md` | Konten kontrak, cara uji, status dan gate empiris. |
| `artifact/README.md`, `artifact/007-stage-06-measurement-acquisition/` | Hasil, trace, laporan, bukti, skrip replay serta snapshot source untuk review. |

Driver, shim dan tes Stage 1–5A, BOM 19/19, GPIO, diagram dan topologi, mekanika, baseline, roadmap, OpenGL serta `src/main.cpp` dipertahankan. Stage 5A snapshot final tidak diedit. Manifest historis Stage 5A mencakup `platformio.ini`. Perbedaan file aktif sebatas penambahan satu token source filter Stage 6.

## Hasil verifikasi

Untuk PlatformIO gunakan `PLATFORMIO_SETTING_ENABLE_TELEMETRY=no PLATFORMIO_SETTING_CHECK_PLATFORMIO_INTERVAL=0`. Hasil berikut adalah bukti dari eksekusi Stage 6.

| Domain | Command dan hasil aktual |
|---|---|
| Baseline native biasa dan sanitizer | `pio test --project-dir code_hardware -e native` dan `bash code_hardware/scripts/verify_native_sanitizers.sh`. Exit 0, masing-masing 85/85 sebelum source baru. |
| TDD RED dan suite lokal | G++ C++17 dan Unity bawaan menautkan stub sementara, driver dan suite Stage 6. Executable RED exit 20 dengan 20 assertion failures. Setelah fix alias profile, tes RED tambahan memberi `Expected 160 Was 170` sebelum perbaikan. `pio test --project-dir code_hardware -e native -f native/test_measurement_acquisition` final exit 0, 22/22. [Log native](evidence/native-output.txt) |
| Regresi native akhir | `pio test --project-dir code_hardware -e native` exit 0, **107/107**, termasuk baseline 85 dan 22 Stage 6. Fuzz deterministik menjalankan 1.024 attempt dengan seed `0x0605A017`. [Log native](evidence/native-output.txt) |
| ASan/UBSan | `bash code_hardware/scripts/verify_native_sanitizers.sh -v` exit 0, **107/107** pada tujuh suite, leak detection aktif. Sanitizer mencakup jalur host yang dieksekusi dengan shim. [Output sanitizer](evidence/sanitizer-output.txt) |
| Mutasi | `python artifact/007-stage-06-measurement-acquisition/evidence/replay_mutations.py` exit 0, kontrol 22/22 dan **16/16** mutan gagal pada assertion. Hash input tetap sama. [Output](evidence/mutation-output.txt) · [Skrip](../evidence/replay_mutations.py) |
| ESP32 | `pio run --project-dir code_hardware -e esp32doit-devkit-v1 -e smoke_02_i2c_scan -e smoke_03_tcs34725 -e smoke_04_hcsr04 -e smoke_05_oled -e smoke_06_servo_s1 -e smoke_07_servo_s2` exit 0, **7/7**. Warning yang teramati dari variabel tidak terpakai pada ESP32Servo terpin. [Output build](evidence/build-output.txt) |
| Compiler dan static | G++ `-O2 -Wall -Wextra -Werror -Wshadow -fstack-usage` exit 0 untuk source aplikasi. Frame host `acquire()` tercatat 256 byte dengan optimizer yang dipakai, tanpa klaim ukuran call chain atau stack target. `nm` memeriksa dependensi fungsi serta object ESP32 yang terkompilasi. Pipeline yang tidak dipanggil terbuang dari ELF produksi. [Bukti statis](evidence/static-output.txt) |
| Wokwi | `wokwi-cli lint .` dan pemeriksaan 27 koneksi exit 0. Lint memberi dua warning resistor cadangan dan tiga info tipe part yang terdokumentasi. Runtime **NOT RUN**, token tidak tersedia. [Bukti statis](evidence/static-output.txt) |
| Runtime ESP32 dan bench | **NOT RUN / PENDING_PHYSICAL_VALIDATION**. Build dan shim tidak membuktikan waktu perangkat, integritas objek fisik, suplai, jendela chamber atau kestabilan frame optik. |

Superpowers dipakai secara manual untuk eksekusi, TDD, systematic-debugging, review independen dan verifikasi sebelum kesimpulan. Review memicu tes alias profil, oracle sudut nonnol dan variasi fault timeout. Matriks memisahkan **27 skenario rencana** dan **dua skenario tambahan** dari jumlah fungsi Unity.

## Residual dan handoff

Gate lokal siap direview. Profil fisik Stage 5B, validasi bahwa buah yang sama tetap stabil dan terbaca oleh kedua sensor, serta timing/kelistrikan nyata masih terbuka. Stage 7 memiliki presence/exit, Stage 10 memiliki penjadwalan dan interlock, Stage 17/18 memiliki bukti integrasi dan evaluasi akhir. Fixture sintetis memberikan bukti software sesuai label domain. Penerimaan penuh Stage 6 tetap bergantung pada 5B dan validasi akuisisi fisik yang sah. Tunggu review dan acceptance Doni untuk arsip final sesuai STD-ARTIFACT-01.
