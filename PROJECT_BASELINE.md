# Orange Sorter — PROJECT_BASELINE

**Versi:** MVP v1  
**Status:** Pengadaan dan arsitektur MVP dikunci oleh pemilik proyek; kalibrasi fisik dan parameter implementasi belum seluruhnya disahkan.  
**Referensi mekanik:** REV D-S v1.2 EC-01.  
**Repository:** `Doni-15/orange-sorter`, branch `master`.  
**Catatan integrasi:** Keputusan yang disetujui tercatat pada [rekonsiliasi Stage 1](artifact/001-stage-01-color-sensor/002-reconciliation-and-plan.md) dan [indeks progres](artifact/README.md).

> Penerimaan lokal paket 018 tercatat sebagai keputusan historis. Doni menggantikannya dengan status remediasi setelah menerima putusan QA 019. Firmware 018 dan prosedur kelistrikan yang berkonflik di arsip belum layak dipakai untuk commissioning fisik. [Status remediasi 020](artifact/020-independent-qa-remediation/000-checkpoint.md)

## 1. Aturan keputusan

- `LOCKED`: keputusan yang disetujui pemilik proyek atau persyaratan eksplisit soal. Perubahan membutuhkan alasan, bukti, analisis dampak, dan persetujuan.
- `NOMINAL`: nilai awal yang tercantum pada konfigurasi/desain; bukan hasil pengukuran fisik.
- `CALIBRATION_REQUIRED`: nilai yang harus diperoleh atau divalidasi melalui pengukuran fisik. Jangan menetapkannya sebagai nilai final sebelum ada bukti.
- `PENDING_APPROVAL`: usulan belum disetujui; jangan diimplementasikan sebagai keputusan final.
- `DEFERRED`: sengaja ditunda dari MVP, bukan otomatis dihapus dari target akademik.
- Satu parameter memiliki satu definisi aktif. Gunakan konstanta bertipe dan satuan eksplisit; jangan menyalin nilai konfigurasi ke driver, FSM, test harness atau simulator tanpa alasan. Nilai ekspektasi independen untuk pengujian tetap diperbolehkan.
- Dokumen ini adalah indeks keputusan lintas tim, bukan header runtime. Pertahankan pemilik konstanta yang sudah ada (`Pins.hpp`, `HardwareConfig.hpp`, dan konfigurasi domain lain yang ditemukan melalui audit). Jangan membuat header monolitik atau sumber nilai kedua. Jika diperlukan, satu header facade hanya mengimpor konfigurasi, tanpa mendefinisikan ulang nilainya.
- Konstanta register/protokol privat tetap berada pada driver yang memilikinya. Secret, token Blynk, WiFi dan kredensial bukan konstanta publik; jangan commit.
- Jangan menambah komponen, library, fitur, pin, atau mengganti perangkat hanya karena alternatif terlihat lebih baik. Utamakan komponen yang sudah dibeli.
- **STD-TEST-01 — Behavioral Testing.** Test double dan shim harus memvalidasi kontrak perilaku yang relevan. Pengujian harus mampu mendeteksi regresi.
- Cakupan, bukti, dan penerimaan tes mengikuti [STD-TEST-02 sampai STD-TEST-08](#11-standar-cakupan-dan-penerimaan-pengujian).

## 2. Hardware Baseline — LOCKED

Satu unit alat, tanpa solder, tanpa conveyor, tanpa saklar tambahan, tanpa sekring eksternal secara kondisional, tanpa OLED/LCD untuk MVP sementara.

| No. | Barang | Jumlah | Spesifikasi pengadaan |
|---:|---|---|---|
| 1 | ESP32 DOIT DevKit V1 | 1 | 30 pin, header terpasang |
| 2 | TCS34725 | 1 | I2C, LED bawaan, kompatibel 3,3 V, header terpasang |
| 3 | HC-SR04 | 1 | 5 V, 4 pin |
| 4 | SG90 | 1 | Servo posisi 180°, horn dan baut |
| 5 | MG996R | 1 | Metal gear, servo posisi 180° |
| 6 | Horn aluminium | 1 | 25T, cocok dengan spline MG996R |
| 7 | Breadboard | 1 | 400/830 titik |
| 8 | Jumper | 1 paket | MM, MF, FF |
| 9 | Charger Infinix 45 W | Sudah ada | Mode 5 V 3 A nominal; validasi charger dan kabel aktual |
| 10 | USB-C female terminal sekrup | 1 | 5 V, rating 3 A, CC bawaan, tanpa trigger fast charging |
| 11 | Terminal distribusi | 2 | Common bus, 8 titik, minimal 5 A |
| 12 | Resistor 1,2 kΩ | 2 | Metal film 1%, 1/4 W |
| 13 | Resistor 2 kΩ | 2 | Metal film 1%, 1/4 W |
| 14 | Kapasitor elektrolit | 1 | 1000 µF 16 V |
| 15 | Kapasitor keramik | 2 | 100 nF, 104 |
| 16 | Kabel daya merah | 1 m | Tembaga serabut AWG 18–20 |
| 17 | Kabel daya hitam | 1 m | Tembaga serabut AWG 18–20 |
| 18 | Konektor servo berkabel | 2 | Cocok dengan servo, rating arus memadai |
| 19 | USB data ESP32 | 1 | Sesuai port; gunakan yang ada |

Pengadaan terkunci tidak sama dengan kelulusan bench test. Charger, kabel, terminal, dan servo harus terbukti kompatibel. Tanpa sekring eksternal hanya diterima bila proteksi arus berlebih/korsleting adaptor dan rating semua jalur terbukti memadai. Jika verifikasi gagal, hentikan penggunaan konfigurasi daya tersebut; ajukan penyelesaian berbukti, jangan mengganti daftar diam-diam.

## 3. Wiring dan GPIO

Pemilik definisi pin: `code_hardware/include/config/Pins.hpp`.

| Sinyal | GPIO | Status |
|---|---:|---|
| I2C SDA | 21 | LOCKED |
| I2C SCL | 22 | LOCKED |
| HC-SR04 TRIG | 5 | LOCKED baseline; uji boot fisik |
| HC-SR04 ECHO | 18 | LOCKED, melalui pembagi tegangan |
| PWM S1 SG90 | 23 | LOCKED |
| PWM S2 MG996R | 19 | LOCKED |

GPIO25 adalah fallback terdokumentasi untuk TRIG hanya jika pengujian boot menunjukkan masalah. Bukan pin aktif atau perubahan yang disetujui.

- Rail A: USB laptop untuk ESP32, 3,3 V dari ESP32 untuk TCS34725.
- Rail B: charger Infinix melalui kabel HP dan konektor USB-C, terminal 5 V dan GND untuk SG90, MG996R, HC-SR04.
- Common GND wajib; jalur positif Rail A dan B tidak disatukan. Jalur arus servo tidak melewati breadboard atau jumper Dupont biasa.
- ECHO → 1,2 kΩ → GPIO18; GPIO18 → 2 kΩ → GND. Nominal output 3,125 V pada input 5 V. Verifikasi dengan multimeter sebelum menghubungkan GPIO.
- Kapasitor dipasang paralel 5 V–GND dengan polaritas elektrolit benar. Cabut USB dan charger sebelum mengubah wiring; colokan charger mudah dijangkau.
- Validasi output 5 V, kemampuan suplai beban, kestabilan dan proteksi sebelum pengoperasian. Jangan mengaktifkan mode 9/11/12 V atau tegangan fast charging lain.

### Standar bus I²C

- **STD-I2C-01 — Single Bus Owner.** Seluruh transaksi I²C menggunakan satu task pemilik bus. Jika arsitektur multi-task diperlukan, serialisasi harus mencakup seluruh transaksi hingga buffer RX selesai dikonsumsi.
- **STD-I2C-02 — Bus Initialization.** Inisialisasi pertama bus wajib menggunakan [Pins.hpp](code_hardware/include/config/Pins.hpp) dan [HardwareConfig.hpp](code_hardware/include/config/HardwareConfig.hpp) sebagai sumber konfigurasi resmi.

## 4. Parameter hardware dan statusnya

Pemilik nilai aktif: `code_hardware/include/config/HardwareConfig.hpp`. Tabel berikut adalah snapshot review, bukan sumber definisi C++ kedua. Perubahan yang disetujui wajib menyelaraskan dokumentasi dan seluruh consumer terkait.

| Parameter | Nilai saat review | Status |
|---|---|---|
| I2C clock | 100000 Hz | LOCKED baseline |
| Alamat TCS34725 | 0x29 | LOCKED |
| ID TCS34725 yang diharapkan | 0x44 | LOCKED contract untuk perangkat terpilih |
| ADC RGBC ceiling | 65535 | Batas representasi, bukan clipping semua exposure |
| Saturation guard | 60000 count | NOMINAL, batas atas guard digital |
| Integration time | ATIME `0xEB`, 50,4 ms nominal | CALIBRATION_REQUIRED |
| Gain | 4x | CALIBRATION_REQUIRED |
| HC-SR04 trigger pulse | 10 µs | NOMINAL baseline |
| HC-SR04 echo timeout | 30000 µs | NOMINAL |
| Kecepatan suara | 0,343 mm/µs | NOMINAL |
| HC-SR04 dead zone | 20 mm | NOMINAL spesifikasi |
| EC-01 alpha dari normal ramp | 35° | CALIBRATION_REQUIRED |
| EC-01 d0 | 165 mm | CALIBRATION_REQUIRED |
| Servo PWM | 50 Hz | LOCKED baseline |
| S1 mechanical closed/open | 0° / +90° | CALIBRATION_REQUIRED |
| S1 pulse envelope | 500–1500 µs | CALIBRATION_REQUIRED |
| S1 inverted mount | false | CALIBRATION_REQUIRED |
| S2 mechanical hard-stop guard | −38° / +38° | CALIBRATION_REQUIRED |
| S2 neutral offset | 90° | CALIBRATION_REQUIRED |
| S2 pulse envelope | 500–2500 µs | CALIBRATION_REQUIRED |
| S2 inverted mount | false | CALIBRATION_REQUIRED |
| S2 W1/W2/W3 mechanical target | −35° / 0° / +35° | CALIBRATION_REQUIRED |
| OLED address / size / reset | 0x3C / 128×64 / −1 | DEFERRED; pertahankan kontrak |

Nilai sudut mekanik berbeda dari sudut PWM servo. Jangan langsung menggerakkan horn terpasang menggunakan pulse envelope nominal. Kalibrasi endpoint tanpa beban/horn sebelum integrasi.

Diameter EC-01 menggunakan model geometri yang sudah ada: `D_est = (d0² − d²)/(d + d0 cos(alpha))` dengan jarak dalam mm. Jangan memakai d0 vertikal lama 140 mm. Kalibrasi terhadap jangka sorong; formula simulator bukan bukti akurasi fisik.

## 5. Kontrak fungsional

- Kematangan: Unknown = −1, Mentah = 0, Setengah Matang = 1, Matang = 2.
- Ukuran independen: Unknown = −1, Kecil = 0, Sedang = 1, Besar = 2.
- TargetBin: None = −1, W1 = 0, W2 = 1, W3 = 2. W1 mentah, W2 setengah matang, W3 matang.
- Urutan: S1 menahan buah → sensor membaca → klasifikasi lokal → S2 mengarah → tunggu stabil → S1 melepas → tunggu buah lewat → S1 menutup → catat dan kirim hasil. Jangan menggerakkan S2 ketika S1 terbuka. Tanpa feedback posisi atau sensor keluar, status fisik tidak boleh diklaim terkonfirmasi.
- Input invalid/klasifikasi Unknown tidak dipaksa menjadi Mentah; gate tetap tertutup pada kondisi tersebut.
- Threshold RGB, threshold diameter, preprocessing, feature order, model AI, waktu settling aktual, presence detection dan parameter kalibrasi belum final. Gunakan status CALIBRATION_REQUIRED atau PENDING_APPROVAL, jangan mengarang nilai.
- Pertahankan baseline threshold dan kontrak Random Forest lokal sesuai desain yang ada. Jangan menetapkan feature order atau normalisasi RF sebelum AI team menyetujui.
- Blynk: pertahankan kontrak V0–V14 yang ada; fitur ditunda tidak menyebabkan renumbering. Audit `08-blynk.md` dan config terkait untuk pemilik definisi lengkap. Jangan commit token.
- Catat RGB, ukuran, kategori, posisi servo yang diperintahkan, dan waktu. Tanpa sinkronisasi waktu, jangan mengarang timestamp; gunakan uptime dengan penanda yang jelas. Sortir lokal tetap berjalan ketika WiFi terputus.

## 6. Persyaratan akademik yang tidak boleh hilang

Sumber: soal PAS resmi FASILKOMTI USU, bagian B–E.

| Persyaratan | Nilai/ketentuan |
|---|---|
| Pembacaan warna akhir | 10 kali, dirata-rata |
| Uji warna | minimal 9 buah, 3 per kelas |
| Uji ukuran | minimal 9 buah beragam ukuran |
| Servo | gerak halus, jeda stabil 1–2 detik |
| Uji integrasi | 15 buah berturut-turut |
| Uji akhir | minimal 30 buah, 10 per kategori, confusion matrix 3×3 |
| Tampilan | LCD/OLED di alat dan Blynk (MVP menunda display lokal, belum dinyatakan dibebaskan oleh dosen) |
| Laporan | BAB 1–6, lampiran kode, bukti uji, screenshot dashboard |

Simulasi Wokwi/OpenGL, native test, build firmware, dan pengujian fisik adalah bukti yang berbeda. Jangan menyatakan PASS tanpa hasil yang dapat diperiksa.

## 7. Stage 1 — disetujui

Doni memberikan `APPROVE BASELINE RECONCILIATION` dan `APPROVE STAGE 1`. [Keputusan dan rencana revisi](artifact/001-stage-01-color-sensor/002-reconciliation-and-plan.md)

- Scope mencakup `begin()`, `isReady()`, `readRaw()`, validitas RGBC, timestamp uptime, penanganan kegagalan, native test dan smoke test terkait.
- Driver memakai Wire langsung dengan empat transaksi word terperiksa. Exposure nominal 50,4 ms dan gain 4× menunggu kalibrasi. Clipping digital Clear dihitung dari ATIME yang diprogram dan batas di §4. Nilai nominal hasil hitung 21504 count. Setiap word bisa berasal dari konversi berbeda. Verifikasi analog dan optik memerlukan pengujian fisik.
- Rata-rata 10×, penjadwalan multi-exposure dan kalibrasi tetap pada Stage 5 roadmap firmware. OLED, HC-SR04, servo, classifier, FSM, cloud dan OpenGL berada di luar implementasi Stage 1.
- Status dan bukti verifikasi tercatat di [indeks progres](artifact/README.md).

## 8. Sinkronisasi dan kontrol perubahan

Coding agent lokal harus membaca AGENTS.md, progress index, bootstrap report, 001-plan.md, semua konfigurasi, enum, test harness, Wokwi, dokumen wiring, komponen, dan definisi geometri yang relevan secara penuh. Laporkan konflik dan duplikasi; jangan menebak file/angka yang belum diperiksa.

Dokumentasi lama yang menyebut adaptor barrel, fuse, switch, pembagi 1 kΩ/2 kΩ, atau OLED aktif perlu diselaraskan dengan keputusan MVP (tetap simpan konteks baseline akademik dan legacy). Jangan diam-diam mengubah kode, simulasi atau versi dependency. Catat file terdampak dan bedakan perubahan dokumentasi dari perilaku runtime.

Setiap usulan perubahan LOCKED wajib mencatat nilai lama, nilai baru, alasan, bukti, dampak hardware/biaya/wiring/firmware/simulasi/test, dan persetujuan pemilik. Untuk nilai kalibrasi, simpan hasil pengukuran, satuan, kondisi uji, metode, dan versi. Jangan mengunci nilai yang belum diukur sebagai hasil fisik.

Sumber repository: `code_hardware/include/config/Pins.hpp`, `HardwareConfig.hpp`, `platformio.ini`, `include/hardware/ColorSensor.hpp`, `include/classification/Classifier.hpp`, `docs/03-hardware.md`, `docs/04-wiring.md`, `docs/08-blynk.md`, `diagram.json`, dan `simulasi_opengl/docs/GEOMETRY.md` serta `SIMULATION.md`. Sumber pengadaan terbaru: keputusan pemilik proyek dalam diskusi MVP v1.

## 9. Wokwi Assembly Reference — LOCKED

**STD-WOKWI-01 — BOM Representation.** Diagram utama MVP menjadi referensi perakitan fisik dan simulasi firmware. Representasikan 19/19 jenis barang di §2 dengan part resmi, custom chip, representasi visual atau anotasi wiring yang jelas. Barang cadangan boleh ditampilkan tanpa koneksi aktif.

**STD-WOKWI-02 — Physical Wiring Parity.** Ikuti §3, [Pins.hpp](code_hardware/include/config/Pins.hpp) dan [wiring aktual](code_hardware/docs/04-wiring.md). Tampilkan ESP32 DOIT DevKit V1 30-pin, TCS34725 custom yang tersedia, HC-SR04, SG90 S1, MG996R S2, breadboard, pembagi aktif 1,2 kΩ/2 kΩ, charger Infinix 5 V/3 A nominal, USB-C female screw terminal, dua terminal common bus, satu 1000 µF dan dua 100 nF, konektor servo, serta seluruh jalur kabel. Pertahankan common ground, jalur positif terpisah, dan warna kabel sesuai wiring. Daya servo dirutekan langsung melalui terminal distribusi. Barrel jack, saklar, sekring eksternal, OLED, dan komponen legacy berada di luar diagram aktif MVP. Fixture historis boleh dipertahankan dengan label yang jelas.

**STD-WOKWI-03 — Beginner-Friendly Layout.** Susun area A sumber daya, B distribusi daya dan kapasitor, C ESP32/breadboard/pembagi tegangan, D sensor, dan E aktuator. Beri label sesuai nama barang yang dibeli. Tunjukkan GPIO, fungsi, tegangan dan polaritas di jalur penting. Horn 25T, konektor dan barang tanpa model native boleh ditampilkan sebagai anotasi atau custom part ringan yang tervalidasi. Lengkapi dengan wiring pin-by-pin dan pemetaan komponen fisik ke representasi virtual.

**STD-WOKWI-04 — Simulation Honesty.** Pada pemetaan, tandai bagian yang disimulasikan dan bagian yang hanya visual. Servo generik menunjukkan respons PWM tanpa karakteristik torsi atau arus MG996R. Representasi suplai dan kapasitor tidak membuktikan proteksi, kemampuan arus atau kestabilan tegangan. Lint, build dan runtime Wokwi dilaporkan terpisah dari bench fisik. Pertahankan satu target firmware produksi dan simpan smoke fixtures secara terpisah.

Doni menyetujui `APPROVE WOKWI ASSEMBLY ROADMAP ADJUSTMENT`. Selesaikan [Wokwi Assembly Reference](code_hardware/docs/10-development-roadmap.md#wokwi-assembly-reference--after-stage-4) setelah Stage 4 dan sebelum perakitan fisik pertama atau awal Stage 5, mana yang lebih dahulu. Checklist wiring untuk pemula mencakup common ground dan distribusi daya, polaritas kapasitor, pembagi ECHO, konektor dan jalur daya servo. Pemetaan fisik ke virtual harus membedakan simulasi aktif dan representasi visual. Full-system integration testing tetap pada [Stage 17](code_hardware/docs/10-development-roadmap.md#stage-17--full-system-integration-testing-wokwi--bench).

Verifikasi part, pin dan format pada [referensi resmi diagram Wokwi](https://docs.wokwi.com/diagram-format). Gunakan [anotasi Wokwi](https://docs.wokwi.com/parts/wokwi-text) atau [definisi custom chip](https://docs.wokwi.com/chips-api/chip-json) untuk representasi yang dibutuhkan.

## 10. Standar pengarsipan deliverable

**STD-ARTIFACT-01 — Snapshot final deliverable yang diterima.**

- Setiap stage atau deliverable yang telah diterima wajib memiliki folder `final/` pada direktori artifact terkait.
- Isi `final/` dibatasi pada deliverable yang telah diterima dan indeks snapshot. Simpan draft dan eksperimen dalam riwayat pekerjaan.
- Source utama tetap berada pada direktori pemiliknya sesuai prinsip SSOT. Gunakan `final/` sebagai snapshot referensi dan lakukan pengembangan pada source utama.
- Setiap pembaruan snapshot wajib memiliki catatan perubahan dan status verifikasi.
- Pertahankan riwayat laporan dan bukti pengujian sebelumnya.
- Indeks [artifact/README.md](artifact/README.md) wajib mencantumkan seluruh deliverable final.

## 10A. Kontrak timing Stage 10A — provisional

Doni memberi `ACCEPT OPTION A` dan `APPROVE REVISED STATE-SPECIFIC TIMING CONTRACT — PROVISIONAL`. Pertahankan Arduino Wire sinkron satu transaksi utuh per slot, cooperative acquisition, dan satu pemilik application loop. [Keputusan yang diterima](artifact/011-stage-10-sorting-fsm/timing-decision/final/README.md)

| Kondisi | Target provisional |
|---|---|
| Jalur sehat RGBC dan state kontrol kritis | Tick ≤4.000 µs, start-to-start ≤5.000 µs |
| Fault dan cleanup I²C pada fase warna terisolasi | Tick ≤8.000 µs, start-to-start ≤10.000 µs, stop lokal ≤18.000 µs |
| Publikasi dan antarping | Elapsed publikasi <2.500 ms. Ping berikutnya ≥61.000 µs setelah hasil dikonsumsi atau cleanup selesai |

Toleransi fault hanya berlaku saat release terinhibisi, S1 dalam holding tervalidasi dan S2 diam. Sampel RGBC pada jalur fault ditolak. Uji stop dari saat request tersedia pada latch lokal dengan timestamp monotonic hingga loop melatch inhibit serta membatalkan kemajuan attempt sebelum dispatch berikutnya. Pisahkan respons software, waktu berhenti fisik, dan emergency stop hardware. Analisis healthy RGBC 89,32 ms pada jendela 95,34 ms menyisakan 6,02 ms. Replay 114,32 ms melampaui jendela. Bukti model tidak mengukur exposure fisik atau timing ESP32. Semua target timing baru tetap provisional dan produksi disarmed sampai gate.

## 11. Standar cakupan dan penerimaan pengujian

**STD-TEST-02 — Risk-Based Scenario Coverage.** Setiap stage wajib memiliki matriks skenario yang diturunkan dari requirements, kontrak dan failure modes. Setiap baris mencatat Scenario ID, requirement atau invariant, kondisi awal, input atau fault, perilaku yang diharapkan, hasil aktual setelah eksekusi, bukti, domain tes dan status penerimaan. Gunakan FMEA ringan untuk memprioritaskan risiko kerusakan perangkat, salah sortir, kehilangan data dan kegagalan operasi.

**STD-TEST-03 — Boundary & Property Testing.** Cakup happy path, partisi ekuivalensi, batas inklusif atau eksklusif beserta nilai tepat di bawah dan di atasnya, input invalid, ekstrem numerik, overflow, underflow serta enum invalid bila relevan. Gunakan uji properti atau pengacakan deterministik untuk algoritma yang relevan. Catat seed dan kasus yang gagal agar dapat direproduksi. Gunakan C++ native yang tersedia jika sudah memadai.

**STD-TEST-04 — Fault Injection & Recovery.** Injeksi kegagalan pada setiap titik operasi yang relevan, termasuk disconnect, timeout, respons invalid, transaksi parsial, data stale, kegagalan perifer, kegagalan berulang dan pemulihan. Periksa bahwa hasil gagal tidak diterbitkan sebagai data valid, state tetap sesuai kontrak dan efek samping terbatas pada yang diizinkan.

**STD-TEST-05 — Timing & Resource Integrity.** Uji rollover waktu, tick terlambat, perintah berulang, timeout, batas durasi, interval sampling, cleanup resource dan concurrency sesuai kontrak eksekusi. Ukur penggunaan memori dan stabilitas dengan stress atau endurance yang proporsional terhadap risiko. Catat asumsi scheduler dan kepemilikan resource saat menentukan batas waktu.

**STD-TEST-06 — Independent Test Oracle & Mutation Testing.** Turunkan ekspektasi dari spesifikasi, perhitungan independen atau bukti referensi. Fungsi produksi yang diuji tidak boleh menjadi oracle bagi hasilnya sendiri. Terapkan STD-TEST-01 pada shim dan test double. Gunakan TDD RED–GREEN–REFACTOR untuk perilaku baru dan mutasi terarah pada invariant penting. Analisis mutasi yang bertahan, termasuk kemungkinan mutasi ekuivalen. Jumlah tes dan persentase coverage saja tidak memenuhi kriteria correctness.

**STD-TEST-07 — Empirical Validation.** Laporkan native software test, verifikasi statis, build ESP32, runtime Wokwi, simulasi OpenGL, bench fisik dan evaluasi dataset empiris secara terpisah. Labeli data sintetis untuk pengujian software. Rancang uji cahaya, posisi, ukuran, bentuk, kondisi kulit, temperatur, noise, suplai, repeatability dan mekanisme sesuai risiko. Catat kondisi, alat ukur dan resolusinya, ground truth, jumlah pengulangan serta measurement error. Dilarang melakukan stress listrik atau mekanik yang destruktif pada perangkat fisik.

**STD-TEST-08 — Regression & Acceptance Gate.** Pertahankan baseline regresi. Lacak setiap requirement dan invariant penting ke test atau prosedur validasi. Uji kombinasi kecil secara exhaustive dan gunakan pairwise atau kombinasi berbasis risiko untuk domain besar. Catat cakupan yang belum diuji, risiko residual dan blocker. Domain atau skenario yang tidak berlaku diberi alasan. Stage baru dapat disebut fully verified setelah seluruh tes penerimaan wajib dieksekusi, lulus dan memiliki bukti yang dapat diperiksa. Arsipkan deliverable yang diterima sesuai STD-ARTIFACT-01.

Gate regresi native mencakup **AddressSanitizer (ASan)** dan **UndefinedBehaviorSanitizer (UBSan)** untuk modul yang kompatibel. Jalankan suite native biasa dan versi terinstrumentasi dengan toolchain host yang sama. Kegagalan sanitizer menggagalkan gate native. Catat modul yang dijalankan, hasil, dan alasan bila toolchain atau modul tidak kompatibel. Bukti sanitizer terbatas pada jalur yang dieksekusi di host dan shim yang digunakan. Timing perangkat, driver vendor yang tidak terinstrumentasi, serta jalur dan kondisi memori yang tidak dijalankan memerlukan bukti terpisah. [Perintah regresi native](code_hardware/docs/09-testing.md#native-regression-gate)

## 12. Pengembangan software, kalibrasi, dan deployment

Doni menetapkan `APPROVE SOFTWARE-FIRST DEVELOPMENT STRATEGY`. Roadmap utama dan gate empiris tetap berlaku.

**STD-DEV-01 — Software-First Development.** Selesaikan implementasi, integrasi dan verifikasi software yang independen dari hardware. Catat blocker pada bagian yang memerlukan perangkat atau model aktual dan lanjutkan pekerjaan independen sesuai checkpoint. Pisahkan software verification, simulator, ESP32 runtime dan physical acceptance. Isolasi test doubles dan fixture sintetis dari jalur otorisasi fisik. Setiap stage mempertahankan rencana terarah, TDD, risk-based testing, review independen dan evidence tersendiri. Physical acceptance, production timing dan persetujuan arming tetap wajib.

**STD-CAL-01 — Calibration-Ready Architecture.** Pisahkan algoritma dari nilai empiris. Gunakan pemilik konfigurasi dan SSOT yang ada, dengan satuan, validasi, versi, provenance dan aturan kompatibilitas yang eksplisit. Cakupan mencakup referensi putih/hitam, threshold kematangan, batas ukuran, jarak empty chamber, kalibrasi EC-01, range presence/exit, debounce, endpoint dan arah servo, settling, release hold, downstream clearance serta timing empiris yang terbukti perlu. Gunakan profil dari pengukuran yang sah untuk produksi. Pertahankan konfigurasi modular dan hindari framework konfigurasi, database, UI atau registry yang belum dibutuhkan. Remediasi algoritma membutuhkan defect konkret dan regresi.

**STD-DEPLOY-01 — Deployment-Ready Firmware.** Gunakan PlatformIO dan dependency terkunci dengan prosedur **Build → Flash disarmed → Verify → Configure/calibrate → Validate → Arm**. Siapkan build yang dapat direproduksi, revisi hardware eksplisit, kepemilikan konfigurasi, isolasi secrets, safe startup, validasi kesiapan, diagnostik, recovery operator, panduan bring-up dan kalibrasi, serta checklist deployment. Jangan menambah framework deployment tanpa kebutuhan. Flash, bench dan arming memerlukan persetujuan terpisah. Kesiapan build dan hasil native menjadi bukti software. Kesiapan fisik memerlukan pengukuran pada perangkat.

## 13. Interactive Hardware Diagnostics & Commissioning Mode (`STD-DIAG-01`) — LOCKED

Doni mengesahkan **`APPROVE INTERACTIVE HARDWARE DIAGNOSTICS & COMMISSIONING MODE`** dengan identifier resmi **`STD-DIAG-01`** (terverifikasi bebas konflik terhadap `STD-I2C-01..02`, `STD-WOKWI-01..04`, `STD-ARTIFACT-01`, `STD-TEST-01..08`, `STD-DEV-01`, `STD-CAL-01`, `STD-DEPLOY-01`).

**STD-DIAG-01 — Interactive Hardware Diagnostics & Commissioning Mode.**

- **Tujuan:** Memungkinkan anggota tim menguji seluruh komponen hardware dan subsistem melalui satu terminal Serial interaktif tanpa mengedit source code atau mengganti firmware untuk setiap komponen saat hardware tersedia.
- **Arsitektur & Isolasi Produksi:**
  - Menggunakan firmware diagnostik khusus pada environment PlatformIO terisolasi `[env:hardware_diagnostics]`.
  - Menggunakan ulang production drivers (`ColorSensor`, `SizeSensor`, `Display`, `GateActuator`, `SortingActuator`), konfigurasi pin SSOT (`Pins.hpp`), kontrak kalibrasi (`STD-CAL-01`), implementasi ramp dan settling aktuator, kontrak keselamatan & recovery (`OrangeSorter`, `FaultSupervisor`), serta adapter network/cloud setelah tersedia — **tanpa duplikasi algoritma/driver**, tanpa GUI, aplikasi desktop, web server, atau dependency baru.
  - Perintah diagnostik **wajib dikecualikan sepenuhnya** dari production firmware ELF (`[env:esp32doit-devkit-v1]`).
  - Penyortiran otomatis tetap **`DISARMED`** selama diagnostik komponen individual.
- **Menu Serial Interaktif:**
  - Menyediakan menu bernomor minimal: `01` S1 gate open/close, `02` S2 Mentah/W1, `03` S2 Setengah Matang/W2, `04` S2 Matang/W3, `05` S2 standby, `06` TCS34725 RGBC, `07` HC-SR04 distance/diameter, `08` OLED, `09` WiFi, `10` NTP, `11` Blynk, `12` AI/classification, `13` Logger/counter, `14` Offline queue/replay, `15` Controlled integrated sorting cycle, `16` Diagnostic summary, `00` Abort — ditambah boot/self-check dan safe fault diagnostics sesuai kebutuhan (nomor dapat direkonsiliasi terdokumentasi).
  - Parsing perintah Serial wajib berbatas, non-blocking, tervalidasi, memiliki timeout, dan mensyaratkan konfirmasi operator eksplisit.
- **Keselamatan Fisik:**
  - **Nol gerakan aktuator otomatis saat startup** mode diagnostik.
  - Sebelum uji servo (`01`–`05`), operator wajib mengonfirmasi chamber & jalur gerak kosong serta suplai daya & perakitan telah diverifikasi; firmware wajib memvalidasi actuator readiness, endpoint limits, clearance, dan interlock S1/S2; hanya **satu** gerakan aktuator terotorisasi pada satu waktu menggunakan motion ramp & settling policy produksi.
  - **Dilarang raw PWM bypass**, **dilarang menggerakkan S2 ketika S1 tidak mengizinkan**, dan **dilarang unconditional detach atau blind close** pada abort/fault (wajib state-specific containment).
  - Uji aktuator individual tanpa beban tidak harus menunggu model AI siap, tetapi **tidak boleh** mengotorisasi penyortiran buah. Uji siklus sortir terintegrasi (`15`) wajib menggunakan FSM aktual (`OrangeSorter`) dan seluruh readiness gates yang berlaku.
- **Integritas Verdict & Domain Verifikasi:**
  - Status tes wajib menggunakan tujuh nilai eksplisit: `NOT_RUN`, `RUNNING`, `PASS`, `FAIL`, `SKIPPED`, `BLOCKED`, `ABORTED`.
  - Memisahkan empat domain verifikasi: `Software check`, `Measured hardware observation`, `Operator-confirmed observation`, `Cloud dashboard confirmation`.
  - Perintah servo diterima atau commanded endpoint tercapai bukan bukti gerak fisik; uji servo dan OLED wajib meminta konfirmasi operator `Y/N/S`.
  - Sensor menampilkan pembacaan mentah dan hasil validasi terhadap referensi/toleransi bila tersedia; tanpa kalibrasi hanya melakukan raw connectivity/reading checks dan **dilarang memberi `PASS` untuk akurasi terkalibrasi**.
  - Submission Blynk bukan bukti cloud delivery; wajib sesi/device uji terisolasi dan konfirmasi operator terhadap dashboard.
  - Uji AI produksi tanpa model aktual wajib `BLOCKED` atau `NOT_RUN`; fixture sintetis hanya boleh dipakai pada diagnostik software terpisah. **Dilarang fabricated `PASS`.**
- **Format Hasil & Non-Kontaminasi:**
  - Menyediakan session summary, individual retest, dan output Serial CSV machine-readable untuk disimpan ke laptop (tanpa flash persistence).
  - Setiap hasil wajib memuat: `Test ID`, `Component`, `Expected behavior`, `Actual observation`, `Verification domain`, `Status`, `Failure reason`, `Timestamp/uptime`, dan `Firmware/profile/model version` (bila relevan).
  - Event diagnostik **dilarang mencemari** production counters, production event logs, atau production Blynk telemetry.
- **Verifikasi & Urutan Integrasi:**
  - Mandatory deliverable sebelum **Full Software Integration & Deployment Readiness** dinyatakan selesai, dengan rekonsiliasi terhadap fixture `smoke_01`–`08`.
  - Diverifikasi secara lokal pada baseline `>= 319` native & ASan/UBSan tests dengan TDD, independent oracle, targeted mutation testing, kompilasi ESP32, dan independent code review; **tidak menggantikan** physical acceptance (`Stage 17–18`) maupun pengujian akademik (`AT-04`, `AT-05`, `AT-06`). Production timing gate tetap `OPEN`, firmware produksi tetap `DISARMED`, kalibrasi fisik & model RF aktual tetap pending.
  - **Status Implementasi Lokal (`2026-12-14`):** `STD-DIAG-01` dan Full Software Integration (`018`, revisi `18r3`: `Alt-B3 + Alt-B2` Core-0 static TLS-only worker, `Alt-O1` 1-Wire-tx/slot incremental OLED, `[env:timing_14_blynk]`, `[env:hardware_diagnostics]`, complete boot-`DISARMED` production composition, dan single-source `.ino` export) **`LOCAL ACCEPTED AND ARCHIVED`** di [`artifact/018-hardware-diagnostics-and-integration-prep/final/README.md`](artifact/018-hardware-diagnostics-and-integration-prep/final/README.md) ([`START-HERE.md`](artifact/018-hardware-diagnostics-and-integration-prep/final/START-HERE.md)). Ruang lingkup software dibekukan (`FREEZE`); status keseluruhan proyek tetap **`PARTIAL / PENDING PHYSICAL VALIDATION`** dengan production timing gate **`OPEN`** dan firmware produksi **`DISARMED`**.
