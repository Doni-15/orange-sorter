# Stage 7 — Implementasi deteksi kehadiran dan konfirmasi keluar chamber

> Snapshot historis. Status penerimaan dan replay tambahan dicatat pada [gate final](README.md).

13 Desember 2026 WIB · Codex · **READY FOR REVIEW / PARTIAL**. Persetujuan eksplisit Doni `APPROVE STAGE 7` digunakan untuk mengeksekusi rencana tersimpan. Working tree lokal `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`, berisi perubahan Stage 1–6 sebelumnya. Stage 1–6 tetap **LOCAL ACCEPTED / PARTIAL**. [Rencana](../001-plan.md) · [Gate Stage 6](../../007-stage-06-measurement-acquisition/final/README.md)

## Hasil implementasi dan keputusan

- `FruitPresenceTracker` memisahkan latch keadaan chamber dari evidence hidup. Jendela dan provenance divalidasi dari salinan profil sintetis eksplisit. Tracker memeriksa age, gap dan serial ID, menolak replay, serta menutup streak saat ada fault, jeda panjang atau pergantian consumer. No sample dari poll yang belum due dapat dilewati tanpa mengarang sebuah echo. `UnexpectedEmpty` menangani chamber yang teramati kosong sebelum release marker dengan mempertahankan latch; pemulihan memerlukan bukti Fruit baru. [Kontrak dan implementasi](source-review.md)
- Marker harus sesuai cycle Occupied dengan evidence Fruit yang masih segar. Ia menghapus streak sebelum marker dan memberlakukan cutoff waktu capture yang eksklusif. Empty berturut-turut yang sah memindahkan state ke Empty dan memancarkan satu Exit. Reset eksplisit membatalkan latch dan arm serta mempertahankan watermark ID dalam sesi. Setelah restart gunakan sesi baru. Tracker tidak mengakses sensor ataupun aktuator secara langsung.
- `UltrasonicSampler` memiliki satu instans driver `SizeSensor` privat. GPIO, pulseIn, median dan EC-01 tetap di driver yang sudah diterima. Raw memeriksa guard idle 61.000 µs sejak return terakhir sebelum memicu paling banyak satu ping; batch memakai guard yang telah dimiliki `SizeSensor::readSize()`. Semua return batch menggeser guard raw, termasuk error tanpa ping. Driver aktual mengembalikan `SizeSensorError::OutOfRange` saat mayoritas echo di luar jendela buah. Nama `InvalidMeasurement` pada rencana historis tidak merujuk enum aktual. [Driver yang dipakai](../../../code_hardware/src/hardware/SizeSensor.cpp)
- Skenario integrasi native mengikat callback ukuran Stage 6 ke sampler yang sama dengan jalur presence. Adapter fixture memeriksa kecocokan profil dan menginvalidasi evidence sebelum menjalankan attempt. Uji menutup sukses, gagal warna, timeout batch, deadline sebelum fase ukuran, scheduler delay dalam batch, dan hasil ukuran sah yang kembali terlambat. Driver ukuran dan pipeline Stage 6 adalah kode produksi. Waktu dan hasil warna pada fixture ini terkontrol. Wiring produksi, pelaksanaan pause lintas consumer, pelepasan mekanis dan penentuan scheduling tetap milik Stage 10. [Fixture integrasi](../../../code_hardware/test/native/test_fruit_presence/SamplerChecks.hpp)

## Perubahan file

| File | Fungsi perubahan |
|---|---|
| [FruitPresenceTracker.hpp](../../../code_hardware/include/application/FruitPresenceTracker.hpp) · [FruitPresenceTracker.cpp](../../../code_hardware/src/application/FruitPresenceTracker.cpp) | API presence dan event, state dan debounce, validasi provenance, timing, cutoff, reset serta recovery. |
| [UltrasonicSampler.hpp](../../../code_hardware/include/application/UltrasonicSampler.hpp) · [UltrasonicSampler.cpp](../../../code_hardware/src/application/UltrasonicSampler.cpp) | Boundary pemilik HC-SR04. Satu driver privat, raw poll yang dijaga, delegasi batch dan rebase pada return. |
| [Suite native Stage 7](../../../code_hardware/test/native/test_fruit_presence/) | `test_main.cpp`, `TrackerChecks.hpp`, `SequenceChecks.hpp`, `SamplerChecks.hpp`. Behavioral tests, oracle, trace GPIO dan integrasi dengan Stage 6. Shim lama dipakai tanpa edit. |
| [PlatformIO](../../../code_hardware/platformio.ini) | Tambahkan dua source Stage 7 pada `build_src_filter` native. Build filter ESP32/smoke dan manifest dependency tetap. Script sanitizer yang ada menjalankan filter native yang sama. |
| [Indeks](../../README.md) · [Document traceability](../../../code_hardware/docs/11-requirements-traceability.md) | Tambah status dan tautan evidence Stage 7 dengan riwayat Stage 1–6 dipertahankan. |
| [Matriks aktual](requirements-and-tests.md) · [Snapshot source](source-review.md) · [Evidence](evidence/) | Catat 42 skenario, keputusan serta bukti reproducible. Arsip `final/` menunggu acceptance. |

Konfigurasi interval tetap di `SystemConfig::kSizePingIdleUs`. Pin, timeout, rating dan satuan raw tetap berasal dari konfigurasi serta driver yang diterima. Fixture memegang jendela Empty, nilai chamber sintetis dan policy debounce/age/gap. Belum ada profil fisik aktif. BOM, GPIO, topologi, desain mekanik, OpenGL, Stage 1–6, kontrak model, dan standar proyek tidak berubah. Firmware belum memanggil komponen baru dari `main`/FSM.

## Verifikasi dan review

Commands dijalankan dari root repo. Test dan build di bawah berstatus exit 0 kecuali langkah RED dan replay mutasi pertama yang tertera.

| Domain | Command | Hasil aktual |
|---|---|---|
| Baseline sebelum source berubah | `pio test --project-dir code_hardware -e native` dan `bash code_hardware/scripts/verify_native_sanitizers.sh` | 107/107 pada keduanya. [Baseline native](../evidence/baseline-native.txt) · [Baseline sanitizer](../evidence/baseline-sanitizer.txt) |
| Targeted RED/GREEN | `pio test --project-dir code_hardware -e native -f native/test_fruit_presence` | Dua assertion gagal pada stub sesuai ekspektasi dan dua lulus setelah implementasi. Runner mencatat SIGINT setelah assertion pada RED; tidak dipakai untuk menghitung hasil akhir. [RED](../evidence/tdd-red.txt) · [GREEN](../evidence/tdd-green.txt) |
| Native/sequence | `pio test --project-dir code_hardware -e native -v` | 125/125, termasuk 107 regression dan 18 test Stage 7. [Output](evidence/native-output.txt) |
| ASan/UBSan | `bash code_hardware/scripts/verify_native_sanitizers.sh -v` | 125/125, termasuk stress. Instrumentasi host dan shim, bukan cakupan seluruh firmware/runtime ESP32. [Output](evidence/sanitizer-output.txt) |
| Mutation | `python -u artifact/008-stage-07-fruit-presence/evidence/replay_mutations.py` | Kontrol 18/18, 24/24 mutasi dideteksi assertion pada replay akhir, tanpa perubahan hash source aktif. [Output](evidence/mutation-output.txt) |
| Build ESP32 | `pio run --project-dir code_hardware -e esp32doit-devkit-v1 -e smoke_04_hcsr04` | 2/2. Kompilasi source baru pada produksi. Smoke 04 pengujian diagnostik raw yang sudah ada. Ada warning unused-variable pada ESP32Servo terpin. Tujuh build sebelumnya tetap bukti historis Stage 6. [Output](evidence/build-output.txt) |
| Statis | `git diff --check`, `sha256sum -c artifact/008-stage-07-fruit-presence/evidence/source.sha256`, pemeriksaan scope dan tautan dengan Python | Dokumen, snapshot dan hashes cocok. Satu-satunya perubahan build config adalah filter native Stage 7. [Output](evidence/static-output.txt) |
| Wokwi dan bench | — | Wokwi **NOT RUN**. B01–B05 **PENDING_PHYSICAL_VALIDATION**. Tidak ada flashing atau pengujian fisik. |

Superpowers `using-superpowers`, `executing-plans`, `test-driven-development`, `systematic-debugging`, `requesting-code-review` dan `verification-before-completion` diterapkan manual. Reviewer independen read-only tidak menemukan defect material dalam kontrak sinkron. Catatan implementasi ditindaklanjuti dengan cast clock eksplisit, edge cases cutoff/pause pada native, serta koreksi nama enum pada laporan ini. Scope review tidak mencakup eksekusi ESP32, bench, atau integrasi Stage 10.

### Sequence dan mutasi

- Oracle membandingkan setiap langkah memakai suffix observasi berlabel pada timeline 64-bit, terpisah dari streak, klasifikasi dan aritmetika clock produksi. Enumerasi mencakup enam simbol, panjang 0–5 dari empat prefix state, **37.324 jejak** dan **272.470 langkah**. Replay akhir mencatat 18.878 Arrival dan 108 Exit, termasuk edge awal saat membangun prefix. Random seed `0xEC010007` menghasilkan 20 jejak dan 10.000 langkah dengan rollover, reset, pause, marker, replay dan fault. Tidak ditemukan counterexample pada dua suite oracle. [Bukti sequence](evidence/native-output.txt)
- Stress berbasis seed `0x735E0007` menjalankan 1.000 operasi dan 1.788 ping virtual. Oracle GPIO memeriksa pin, transisi level, durasi pulsa, timeout yang diteruskan, konsumsi ECHO dan jarak antarputus ECHO hingga raw berikutnya ≥61.000 µs. Build sanitizer mengulang skenario tersebut. [Bukti stress dan sanitizer](evidence/sanitizer-output.txt)
- Replay awal mendeteksi 22/24. **M06b** bertahan karena timestamp pre-marker di fixture lama juga melanggar interval minimum 61 ms, sehingga masih ditolak lewat guard lain. Revisi membuat ketiga timestamp boundary memenuhi interval sehingga mengisolasi cutoff marker. **M10b** bertahan karena fixture hanya menguji sesudah stale sample menghapus evidence atau setelah evidence kedaluwarsa. Revisi mengecek live evidence segera ketika failure warna kembali sangat cepat, dengan jarak timestamp cutoff yang lolos guard interval independen. M06b dan M10b lalu gagal tepat pada assertion perilaku. Replay akhir mencakup seluruh M01–M11. [Replay awal](evidence/mutation-first-pass.txt) · [Replay akhir](evidence/mutation-output.txt) · [Skrip](../evidence/replay_mutations.py)

## Residual dan handoff

Jumlah/identitas jeruk, kesamaan buah yang dibaca sensor warna dan jarak, seluruh penyebab echo abnormal, gerak servo, dan landing bin belum dapat disimpulkan dari echo atau marker. Window dan debounce provisional perlu profil Stage 5B serta validation B01–B05. Jam berupa AwaitingExit yang belum dikonfirmasi tetap perlu interlock dan kebijakan recovery tahap integrasi. Satu ping yang due dapat memblokir selama timeout nominal 30 ms ditambah pulse dan overhead. Firmware build belum mengukur blocking/scheduling latency perangkat ataupun physical detection latency.

Keterlacakan seluruh 42 skenario tersedia, dengan 37 hasil lokal dan lima bench yang belum dijalankan. Stage 7 tetap **PARTIAL** dan menunggu review/acceptance sebelum `final/`. Handoff selanjutnya adalah review lokal Stage 7, dengan bukti Stage 5B dan izin bench sebagai prasyarat empiris serta Stage 10 sebagai gate integrasi. [Matriks aktual](requirements-and-tests.md) · [Source lengkap](source-review.md) · [Protokol bench](empirical-protocol.md)
