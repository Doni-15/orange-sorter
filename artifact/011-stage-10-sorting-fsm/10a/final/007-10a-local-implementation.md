# Stage 10A — Implementasi akuisisi kooperatif lokal

**13 Desember 2026, WIB · Codex · READY FOR LOCAL REVIEW.** Doni menerima Option A dan kontrak timing per state secara provisional. Stage 10A dibatasi pada software lokal dan fixture disarmed. Production timing gate **OPEN**, Stage 10 keseluruhan **PARTIAL**, Stage 10B **NOT STARTED**, Stage 10C **PENDING**. [Kontrak baseline](../../../../PROJECT_BASELINE.md#10a-kontrak-timing-stage-10a--provisional) · [Arsip keputusan](../../timing-decision/final/README.md)

## Baseline dan keputusan implementasi

Branch `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`. Baseline sebelum edit adalah 151/151 native dan 151/151 ASan/UBSan. Perubahan working tree sebelumnya dipertahankan. Superpowers TDD, systematic debugging, requesting code review, dan verification-before-completion diterapkan manual. Bukti RED guard menunjukkan dua assertion gagal pada guard sementara, lalu GREEN ketika durasi dan gap diberlakukan. Review independen menemukan celah grading sebelum dispatch, sesudah drain dan ketika restore masih tertunda. Tambahan regression dan mutasi menguji bahwa celah ini tidak kembali. [RED](evidence/10a-timing-red.txt) · [GREEN](evidence/10a-timing-green.txt) · [Baseline native](evidence/10a-local-baseline-native.txt) · [Baseline sanitizer](evidence/10a-local-baseline-sanitizer.txt)

| File aktif | Tanggung jawab dan dampak |
|---|---|
| [AcquisitionTiming.hpp](../../../../code_hardware/include/application/AcquisitionTiming.hpp), [SystemConfig.hpp](../../../../code_hardware/include/config/SystemConfig.hpp) | Grade Healthy/Contain/Overrun berdasarkan elapsed dan gap modular. Toleransi fault memerlukan release inhibited, validated S1 hold dan S2 stationary pada kedua sisi pengukuran. Konstanta us/ms memiliki satu owner. |
| [CooperativeAcquisition.hpp](../../../../code_hardware/include/application/CooperativeAcquisition.hpp), [CooperativeAcquisition.cpp](../../../../code_hardware/src/application/CooperativeAcquisition.cpp) | Snapshot profil, reserve HC-SR04, satu operasi per poll, pemeriksaan elapsed sebelum dispatch dan setelah pekerjaan, serta stop lokal dan cleanup. Inhibit dilatch sebelum drain. Overrun yang sudah teramati mengakhiri cleanup Wire dengan quarantine bila restore belum selesai. Partial result dan hasil yang terlambat dibuang. Terminal result dikembalikan sekali. |
| [ColorSensor.hpp](../../../../code_hardware/include/hardware/ColorSensor.hpp), [ColorSensor.cpp](../../../../code_hardware/src/hardware/ColorSensor.cpp) | Tambahan cursor preflight, AEN off/on, reset AVALID, status dan empat word terpisah, write/readback restore. Wait exposure berupa checkpoint. Primitive Wire dan averaging/cutoff sama dengan jalur lama. Semantik sinkron Stage 1/5A tetap tersedia. |
| [EchoCapture.hpp](../../../../code_hardware/include/hardware/detail/EchoCapture.hpp), [UltrasonicSampler.hpp](../../../../code_hardware/include/application/UltrasonicSampler.hpp), [UltrasonicSampler.cpp](../../../../code_hardware/src/application/UltrasonicSampler.cpp) | Capture rise/fall single generation, timestamp modul, cutoff eksklusif dan pending slot. Satu sampler menguasai Presence/Batch. Raw presence tertahan selama siklus warna dan ukuran. Hasil stale, late, inverted atau invalid tidak dipakai. Cleanup gagal memblokir reuse hingga inisialisasi eksplisit. |
| [SizeSensor.cpp](../../../../code_hardware/src/hardware/SizeSensor.cpp), [UltrasonicReading.hpp](../../../../code_hardware/include/hardware/detail/UltrasonicReading.hpp) | Pertahankan TRIG 2+10 µs dan konversi yang sama. Helper median/EC-01 yang dipakai bersama masih menuntut minimal 3/5 echo dalam jendela chamber. |
| [MeasurementAcquisition.hpp](../../../../code_hardware/include/application/MeasurementAcquisition.hpp), [MeasurementAcquisition.cpp](../../../../code_hardware/src/application/MeasurementAcquisition.cpp), [AcquisitionChecks.hpp](../../../../code_hardware/src/application/detail/AcquisitionChecks.hpp) | Validasi, kalibrasi dan publikasi bersama jalur sinkron lama. Enum diberi tiga entri tambahan untuk Cancelled, TimingViolation, InterlockLost setelah nilai yang sudah ada. Provenance dan timestamp tetap dipertahankan. |
| [timing_10a.cpp](../../../../code_hardware/test/hardware/timing_10a.cpp), [PlatformIO](../../../../code_hardware/platformio.ini) | Fixture build tersendiri, tanpa dependency eksternal tambahan. Menggunakan production Wire dan GPIO yang terkunci. Timeout 2 ms merupakan variabel fixture. Buffer trace tetap 768 baris, Serial di luar interval terukur. |
| [Native Stage 10A](../../../../code_hardware/test/native/test_cooperative_acquisition/), [shim Arduino](../../../../code_hardware/test/native/support/Arduino.h) | Tambah behavioral tests serta jam virtual untuk fault, stop, ownership dan invariant timing. Test lama dipertahankan. |

Source baru dan perubahan dapat diverifikasi melalui [manifest source](evidence/10a-local-source.sha256). Source fixture juga disimpan byte-for-byte dalam [snapshot review](evidence/timing_10a.cpp.txt). Entry point produksi tetap idle dan tidak mengomposisi pipeline ini. Tidak ada migrasi transport, worker, classifier, FSM, arming, perubahan BOM, GPIO, dependency terkunci, wiring, OpenGL, atau mekanika.

Wire tetap sinkron per transaksi dan tidak dapat diinterupsi oleh software stop. Stopwatch setelah return menahan publikasi atau dispatch berikutnya. Saat aman dan tidak ada overrun, cleanup memakai maksimal dua transaksi restore/readback dengan budget terpisah 28 ms, diturunkan dari dua gap fault dan satu durasi tick fault. Gagal restore atau kehilangan guard holding membuat driver unready. Kehilangan cutoff batch dan global mencegah pengiriman data, termasuk saat cleanup belum lulus. Native clock menguji perilaku ketika elapsed disuntikkan. Trace fixture mencatat durasi seluruh `poll()` sampai return, meliputi tail bookkeeping yang tidak dapat dijamin dengan sample clock terakhir dalam code.

## Matriks verifikasi aktual

| ID / domain | Skenario dan hasil aktual |
|---|---|
| T01 / native | Durasi 3.999/4.000/4.001 dan 7.999/8.000/8.001 µs, gap 4.999/5.000/5.001 dan 9.999/10.000/10.001 µs. Overrun sebelum dispatch menahan Wire. Fault allowance ditolak tanpa ketiga guard. **PASS**. |
| T02 / native | 2.499/2.500/2.501 ms pada jejak laten dengan stop bersamaan. Deadline menang pada dan di atas batas, tanpa stale publish. Attempt sehat menyertakan profil sesuai snapshot melewati rollover. **PASS**. |
| T03, T07 / native | Sepuluh frame berbeda dengan counts identik, 95 transaksi total, maksimal satu transaksi per poll. Proof stale AVALID, first-ready 56.319/56.320 µs, final-word 95.339/95.340/95.341 µs, dan NACK dengan delay yang mewakili witness bus-busy. Word yang dijawab OK setelah 4 ms tetap ditolak. **PASS** dengan model Wire. |
| T04, T05 / native | Edge salah generation, edge pre-epoch, rise/fall bising, duplicate edge, cutoff 29.999/30.000/30.001 µs, rollover dan guard 60.999/61.000 µs. Raw↔batch, timeout dan cleanup gagal tidak memungkinkan ping terlalu dini atau reuse. **PASS** dengan fake ECHO. |
| T06 / native | Presence tidak boleh mulai selama warna menguasai sampler, termasuk setelah guard ping cukup. Tracker dan integrasi freshness menuju release tetap gate Stage 10B. **PASS** untuk ownership lokal. |
| F05, F06 / native | Stop pada exit dari preflight, AEN off, exposure, saat word Wire, sebelum/dalam ping dan dekat restore. Overrun setelah cancel menahan restore yang tertunda. Slow drain termasuk di grade seluruh tick. Cleanup gagal menginvalidasi output. **PASS**. |
| I01–I03 / native dan statis | Jalur warna + ukuran dengan driver lokal, profil sintetis tersalin, enam siklus berulang, teardown dini dan recovery. Build filter serta simbol memisahkan fixture dan produksi. **PASS** untuk 10A. FSM belum diuji. |
| V03 / native sanitizer / mutasi | **167/167 native** dan **167/167 ASan/UBSan**, yaitu 151 baseline + 16 test baru. **13/13** mutasi terarah terdeteksi dalam salinan isolasi. [Native](evidence/10a-local-native.txt) · [Sanitizer](evidence/10a-local-sanitizer.txt) · [Mutasi](evidence/10a-local-mutations.txt) |
| V04 / build dan statis | **10/10 build**: satu produksi, delapan smoke, serta fixture timing. Periksa entry point dan simbol untuk status disarmed. [Build](evidence/10a-local-build.txt) · [Integritas](evidence/10a-local-integrity.txt) |
| B04, B06 / runtime | ESP32 timing, Wokwi, bench dan validasi fisik **NOT RUN**. Template tetap kosong. [Prosedur fixture](008-10a-fixture-procedure.md) |

Mutasi tertarget mempertahankan control run dan tidak mengubah working tree. Replay awal menunjukkan dua celah coverage, yaitu uji handoff sebelum guard cukup dan uji stop hanya pada slot yang sudah lambat. Keduanya diperkuat dengan guard yang sudah due dan stop saat transfer sehat. Satu mutasi penghapusan cek awal healthy-grade bertahan karena cek akhir menghentikan hasil yang sama. Mutasi representatif pada grade bersama menguji pelanggaran itu tanpa masking dan tertangkap. [Replay mutasi tahap review](evidence/10a-local-mutations-review.txt) · [Runner](evidence/check-10a-local-mutations.py)

Perintah aktual dari root workspace:

```sh
pio test --project-dir code_hardware -e native -v
bash code_hardware/scripts/verify_native_sanitizers.sh -v
pio run --project-dir code_hardware -e esp32doit-devkit-v1 -e smoke_01_esp32 -e smoke_02_i2c_scan -e smoke_03_tcs34725 -e smoke_04_hcsr04 -e smoke_05_oled -e smoke_06_servo_s1 -e smoke_07_servo_s2 -e smoke_08_integrated -e timing_10a
python3 artifact/011-stage-10-sorting-fsm/evidence/check-10a-local-mutations.py
```

Percobaan build awal fixture mewarisi `lib_deps` dan PlatformIO sempat mengisi cache environment fixture. Run tersebut dihentikan. Build final fixture menggunakan Wire bawaan framework melalui daftar library eksternal kosong khusus fixture. Manifest produksi dan versi terkunci tetap sama. [Percobaan build awal](evidence/10a-fixture-build-initial.txt)

Working tree juga menerima perubahan format di 16 file lain selama sesi. Perubahan tersebut dipertahankan. Perbandingan token dengan source yang diarsipkan mengonfirmasi 15 file token-identik. Pada ColorCalibration.cpp, perubahan token hanya berasal dari perpindahan posisi include header proyek terhadap `<array>`. Regresi dan build di atas menggunakan working tree akhir. [Perbandingan](evidence/10a-external-format-review.txt)

## Handoff

Jangan mengintegrasikan transport ke production main sebelum gate. Bukti yang masih diperlukan adalah actual tick/gap, transaksi Wire sehat dan NACK/bus-busy/timeout/reset, cleanup, stop lokal, exposure, ping/IRQ, deadline, serta overhead instrumentasi. Verifikasi juga kompatibilitas hold dan respons fisik pada 10C. Jendela analitis 89,32 ms dan margin 6,02 ms tetap provisional. Angka build dan replay tidak membuktikan timing fisik ESP32. Pekerjaan berikutnya adalah review lokal dan izin terpisah untuk pengukuran fixture sensor disarmed. Jangan lanjut 10B secara otomatis.
