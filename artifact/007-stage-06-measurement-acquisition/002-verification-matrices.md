# Stage 6 — Keterlacakan, risiko dan matriks verifikasi

12 Desember 2026 WIB · Codex · STD-TEST-01–08 · Skenario Stage 6 **NOT RUN**. Dash pada kolom aktual dan bukti menunggu eksekusi. [Rencana dan timing](001-plan.md) · [Bukti 5A](../006-stage-05-calibration/final/requirements-and-tests.md)

## Requirements ke bukti

| ID | Invariant | Sumber | Skenario |
|---|---|---|---|
| R01 | Warna 10 eksposur dan median lima ping memakai driver 5A. Warna mendahului ukuran dan maksimal satu callback per fase | PAS Tahap 1/2/3, roadmap Stage 6 | A01, A02, A04, V01 |
| R02 | Snapshot atomik, hanya lengkap bila semua fase valid pada satu attempt | Kontrak firmware, roadmap Stage 6, STD-TEST-04 | A01–A06, A10, A13 |
| R03 | Count RGBC, optik unitless dan mm terjaga. Pasangan jarak–diameter konsisten dengan profil. Fitur RF terpisah | Model, kalibrasi dan kontrak AI | A01, A07–A09, A12, V01 |
| R04 | ID dan origin profil ikut snapshot. Sintetis untuk verifikasi lokal. Gate empiris tetap berlaku | Roadmap Stage 5/6, STD-TEST-07/08 | A01, A05, A06, A12, V03, E01–E03 |
| R05 | Sequence per attempt, kesegaran per fase, rollover, recovery | STD-TEST-03–05 | A03, A04, A10, A11, T01, T02, T06 |
| R06 | Admission dan deadline, single owner, batas blocking diketahui sebelum integrasi FSM | Stage 5A, Stage 10, STD-I2C-01/02 | A04, T03–T06, V03, E02 |
| R07 | Isolasi aktuator, counter, classifier dan telemetry, tanpa mutasi data masukan | SRP/SoC, STD-TEST-05 | A04, A12, T06, V02–V04 |
| R08 | Seluruh 85 regresi, sanitizer, build relevan, mutasi, pemisahan domain bukti dan scope | STD-TEST-01–08, STD-ARTIFACT-01 | V01–V05, E01–E03 |

## FMEA dan residual

| ID | Prioritas | Kegagalan dan dampak | Kontrol lokal | Bukti residual |
|---|---|---|---|---|
| F01 | Tinggi | Jeruk bergeser, keluar atau kedua sensor melihat objek berbeda sehingga snapshot lengkap menggabungkan objek | ID dan window mengikat attempt secara logis. A10/T01 | 5B mengukur pose/hold dan view. Stage 7 membuktikan presence/exit. Stage 10 memiliki gate interlock. Stage 17/18 menguji urutan buah nyata. |
| F02 | Tinggi | Pantulan dinding, bentuk, permukaan dan posisi memberi diameter yang terhitung tetapi salah | Driver 5A menolak mayoritas echo luar chamber. A08/A09/V01 menolak tuple korup | 5B P05/P06/P08 menguji caliper, echo kosong dan repeatability. Presence Stage 7 memerlukan bukti tambahan. |
| F03 | Tinggi | Bus contention, partial I²C atau echo timeout menunda loop atau memberi data lama | Fail-fast, admission, deadline dan status asal. A02–A04/T03–T05 | 5B P02/P03/P06 mengukur latency, AVALID dan echo. Stage 10 mendesain respons tick berdasar timing terukur. |
| F04 | Tinggi | Profil sintetis/provisional atau profil rig lain digunakan pada perangkat | Origin, ID dan gate lokal. A05/A12/V03 | 5B memvalidasi profil rig, exposure dan suhu. Otorisasi aktivasi terpisah sebelum integrasi fisik. |
| F05 | Tinggi | Partial, stale, invalid flags, numeric mismatch atau hasil diam-diam di-reuse | Publish atomik, window per fase, validasi geometri. A03/A07–A11/A13 | Timestamp dengan resolusi sama-tick membutuhkan kontrak producer dan trace nyata. |
| F06 | Tinggi | Rail drop, noise atau reboot membuat data plausible yang salah | Discard fault terdeteksi, pertahankan asal status dan konteks sesi. A04/A11/T06 | 5B P01/P02/P07 mengukur rail dan cold boot. Stage 17/18 menguji gangguan yang diizinkan. |
| F07 | Sedang | Count atau nilai optik disalahartikan sebagai fitur RF | Tipe dan payload terpisah. A01/A07/A12/V03 | Stage 8 mengikuti kontrak AI dan golden vectors yang disetujui. |
| F08 | Sedang | Context pinjaman invalid, epoch clock salah, atau caller concurrent | Binding eksplisit, single caller, clock bersama, sanitizer. A05/T02/T06/V02 | Cek ownership aktual di Stage 10 dan Stage 17. |

## Skenario software lokal

| ID | Requirement | Kondisi awal | Input atau fault | Ekspektasi | Aktual | Bukti | Domain | Status |
|---|---|---|---|---|---|---|---|---|
| A01 | R01–R04 | Binding sah, profil Synthetic ID 17 | Kedua sensor sukses dengan oracle di bawah | Tepat satu warna dengan 10 sampel dan satu ukuran dengan profil eksplisit. Count dan mm tetap. Optik terpisah, `complete=true`, provenance disalin | — | — | Native | NOT RUN |
| A02 | R01/R02 | Dua reader strict | Exhaustive sukses/sukses, gagal warna, gagal ukuran dan keduanya diinjeksi gagal | Sukses hanya saat dua fase lulus. Warna gagal → ukuran tidak dipanggil walau fault kedua terpasang. Tidak ada hasil separuh | — | — | Native | NOT RUN |
| A03 | R02/R05 | Instance sama, result di-assign ulang | Sukses → gagal ukuran → gagal warna berulang → sukses. Callback error menulis payload valid palsu atau tidak mengisi scratch | Semua hasil gagal default invalid. Status asal dan not-run terjaga, sequence baru dan recovery bersih | — | — | Native | NOT RUN |
| A04 | R01/R02/R05–R07 | Adapter memanggil Stage 5A asli melalui shim | NACK, short read, missing byte, ECHO parsial dan timeout. Ulangi dengan dan tanpa reinit caller sesuai kontrak | Abort, status asal utuh, tidak ada probe/retry/reinit tambahan. Cleanup dan ping spacing dimiliki driver | — | — | Native integrasi shim | NOT RUN |
| A05 | R02/R04/R07 | Fixture dapat mengubah binding/provenance | Tiap null context atau callback, ID 0, origin Unspecified/Provisional/Physical dan enum invalid | Binding invalid → `InvalidBinding` tanpa clock. Origin invalid → `ProfileNotAllowed`, ID 0 → `InvalidProfile`. Tidak ada callback sensor | — | — | Native | NOT RUN |
| A06 | R02/R04 | Profil salah | d0, α, jendela invalid. Referensi mismatch exposure, flag false, white≤black, clipped | Geometri ditolak sebelum sensor. Referensi invalid ditolak sesudah warna lewat `InvalidCalibration`, tanpa ping | — | — | Native | NOT RUN |
| A07 | R03 | Warna mock `Ok` | Flag false, count limit−1/limit/limit+1, Clear nol di dalam/luar profil dan out-of-bracket | Flag invalid/clipped → `InvalidColor`, Clear 0 sah bila dicakup referensi. Sampel luar bracket → `ColorCalibrationFailed`. Tahap ukuran belum dijalankan | — | — | Native | NOT RUN |
| A08 | R03 | Warna dan koreksi sah | Ukuran `Ok`, flag false, NaN, ±Inf, ±0, negatif, subnormal atau max float pada jarak/diameter | `InvalidSize`, output default invalid, tidak clamp | — | — | Native | NOT RUN |
| A09 | R03 | Profil valid dengan window inklusif | dMin/dMax, float bertetangga di luar, mendekati d0, diameter positif salah atau satu ULP berbeda | Pasangan konsisten dan dalam domain saja yang lulus. Invalid meski kedua nilai tampak masuk akal | — | — | Native | NOT RUN |
| A10 | R02/R05 | Clock dapat melangkah per callback | Timestamp sebelum awal, di awal, di akhir atau setelah akhir. Size diberi timestamp fase warna, stale atau masa depan | Jendela tiap fase inklusif. Timestamp dari fase lain ditolak bila di luar window sendiri. Dua frame di tick sama boleh lulus bila in-window | — | — | Native | NOT RUN |
| A11 | R05 | Seed 0/1 dan dekat UINT32_MAX | Preflight invalid, timeout dan sukses di sekitar wrap | Nol sentinel. Sequence MAX−1, MAX, 1, 2 tetap berurutan lintas error. Hasil lama tidak berubah oleh attempt baru | — | — | Native | NOT RUN |
| A12 | R03/R04/R07 | Profil 17 lalu 18, dua payload tercatat | Salin ke SortingRecord, bandingkan input sebelum/sesudah dan keluaran terdahulu | ID/origin ikut tersalin; callback memakai profil aktif, profile dan snapshot terdahulu tidak dimutasi, tipe count/optik/fitur model terpisah | — | — | Native / Static | NOT RUN |
| A13 | R02 | Callback melanggar output contract | Non-Ok dengan payload valid, enum status invalid dan Ok tanpa mengisi scratch | Status non-Ok tidak dipakai untuk publish. Ok butuh konten sah; tidak pakai stale data atau default valid | — | — | Native | NOT RUN |
| T01 | R05/R06 | Clock dan sequence dekat wrap | Wrap saat warna, antara fase atau saat ukuran. Timestamp 0 valid | Operasi modular mempertahankan kronologi, deadline dan wrap sequence independen | — | — | Native | NOT RUN |
| T02 | R05 | Clock scripted | Mundur dalam budget atau selisih unsigned melampaui horizon | `TimestampMismatch` untuk regression in-window, `DeadlineExceeded` jika offset melewati budget. Keduanya invalid | — | — | Native | NOT RUN |
| T03 | R06 | Latency preflight/warna discript | Offset mulai warna 499/500/501 ms dan ukuran 1999/2000/2001 ms | Admission cukup hingga batas inklusif. Di atas batas tidak memanggil fase. Tidak ada delay tambahan | — | — | Native | NOT RUN |
| T04 | R06 | Callback dan clock dapat melampaui deadline | Publish 2499/2500/2501 ms. Delay sebelum publish atau callback terlambat `Ok`/error | Publish eksklusif &lt;2500 ms; timeout mengosongkan hasil dan menyimpan status callback. Operasi tidak dibatalkan saat sedang berjalan | — | — | Native | NOT RUN |
| T05 | R06 | Driver Stage 5A lewat shim | ECHO timeout ping awal/akhir, Wire timeout/cancel read dan cleanup akhir, parameter fit | Jeda dan batas model konsisten dengan driver. Fail-stop dan tidak menambah panggilan setelah timeout atau status gagal | — | — | Native integrasi shim | NOT RUN |
| T06 | R05–R07 | Satu instance dan trace kapasitas tetap | ≥1024 attempt seeded, fault berulang, reuse output, latency dan timestamp near deadline | Tidak ada stale state, pemulihan konsisten, sequence/waktu benar, storage tetap. Cek cleanup, host stack dan sanitizer | — | — | Native / Static | NOT RUN |
| V01 | R01/R03/R08 | Semua suite ordinary | `pio test --project-dir code_hardware -e native`, termasuk integration adapter dan diagnostik | 85 baseline + tes baru lulus. Baris diagnostik lengkap berlabel SYNTHETIC; fault dilaporkan terpisah | — | — | Native | NOT RUN |
| V02 | R07/R08 | Toolchain host kompatibel | `bash code_hardware/scripts/verify_native_sanitizers.sh` | ASan/UBSan lulus untuk suite kompatibel, ruang lingkup host dan shim dicatat | — | — | Native | NOT RUN |
| V03 | R04/R06/R07 | Source diff dan ELF | Cek direction dependency, manifest, BOM/GPIO/topologi/OpenGL, boot dan profil fixture | Pipeline terisolasi. Tidak ada fixture/profile sintetis dalam firmware produksi. Roadmap/gate fisik dan Stage 5A tetap terlindungi | — | — | Static | NOT RUN |
| V04 | R07/R08 | Tujuh target build baseline | Build produksi dan smoke; cek warning/ukuran | Tujuh env lulus dengan dependency terpin. `main` tidak menjalankan pipeline | — | — | ESP32 build | NOT RUN |
| V05 | R08 | Kontrol GREEN, snapshot source | Mutasi terarah di salinan sementara | Mutan non-ekuivalen gagal assertion. Mutasi bertahan dianalisis dan hash source cocok setelah replay | — | — | Native / Static | NOT RUN |

## Skenario empiris dan integrasi lanjutan

| ID | Requirement | Kondisi awal | Input atau observasi | Ekspektasi | Aktual | Bukti | Domain | Status |
|---|---|---|---|---|---|---|---|---|
| E01 | R04 | Izin 5B dan profil fisik versi rig | Buah diam, pose/bentuk/permukaan dan echo kosong, pembanding caliper dan trace optik | Repeatability dan atribusi pasangan sensor diverifikasi pada rig. Profile empiris terdokumentasi | — | — | Bench / Empiris | PENDING_PHYSICAL_VALIDATION |
| E02 | R04/R06 | Gate 5B, Stage 7 dan jadwal Stage 10 tersedia | Latency real, fault daya/peripheral yang diizinkan, jeruk bergerak/berganti | Ukur timeout dan tick; uji interlock dan perilaku jika target tak dapat dijaga stabil di Stage 17 | — | — | Bench / Integrasi | PENDING_PHYSICAL_VALIDATION |
| E03 | R04/R08 | Sistem final dan dataset independen, izin tersedia | Uji integrasi per buah dan evaluasi final sesuai roadmap 17/18 | Asal profil dan pengukuran per buah tertelusur. Dataset sintetik, tuning dan hasil akhir terpisah. Gate empiris Stage 6 tetap berlaku | — | — | Bench / Empiris / Integrasi | PENDING_PHYSICAL_VALIDATION |

E01 adalah gate empiris akuisisi Stage 6 setelah 5B. E02 dan E03 melacak risiko yang dimiliki tahap integrasi dan evaluasi akhir. Urutan Stage 7/10/17/18 tetap sesuai roadmap. Wokwi runtime tetap NOT RUN. Bila integrasi nanti memakai Wokwi, laporkan runtime virtual, build, native dan bench pada domain tersendiri. [Protokol 5B](../006-stage-05-calibration/final/empirical-protocol.md) · [Roadmap](../../code_hardware/docs/10-development-roadmap.md)

## Oracle, fixture dan mutasi

- Fixture **SYNTHETIC** independen. RGBC hitam `(100,120,140,160)`, putih `(500,520,540,560)`, average `(200,320,440,560)` memberi koreksi `(0,25; 0,50; 0,75; 1)`. Profil ukuran `d0=160 mm, α=0°, window [80,130] mm` dan d 100 mm memberi D 60 mm dari identitas geometri tegak. Untuk α≠0 pakai vektor maju independen atau golden Stage 5A. Expected dihitung terpisah dari pipeline dan helper produksi yang diuji.
- Test double menegakkan urutan, jumlah, count dan profil callback serta clock/timestamp, dan menolak panggilan yang tidak dijadwalkan. Integrasi native memakai Wire/GPIO dan model konversi TCS yang sudah ada dengan driver asli. Kombinasi outcome kecil diperiksa exhaustive, kombinasi sistem besar berbasis risiko, dan stres deterministic memakai seed `0x0605A017`. Catat seed, indeks, stimulus dan actual.
- Jalankan baseline sebelum perubahan source dan RED pada assertion yang sudah bisa dikompilasi. Catat command, exit code, hasil dan hash mutasi. Enam smoke baseline adalah `smoke_02_i2c_scan`, `smoke_03_tcs34725`, `smoke_04_hcsr04`, `smoke_05_oled`, `smoke_06_servo_s1`, `smoke_07_servo_s2`, ditambah firmware `esp32doit-devkit-v1`. [Skrip sanitizer](../../code_hardware/scripts/verify_native_sanitizers.sh)

| Mutasi | Bukti yang ditargetkan |
|---|---|
| AND → OR pada kelengkapan, atau publish dengan satu fase belum valid | A02/A03/A13 menolak snapshot separuh. Bila substitusi hanya menyentuh check redundan dan ekuivalen karena fail-fast, catat ekuivalensi dan mutasikan jalur publish parsial yang benar-benar dapat dicapai. |
| Reuse output lama atau publish scratch terlalu awal | A03/A10/A13 gagal pada stale payload, partial atau ID lama. |
| Mengabaikan error atau mengubah not-run jadi Ok | A02–A04 gagal pada failpoint atau status yang salah. |
| Bypass validasi origin, ID atau geometri | A05/A06/V03 mendeteksi callback terlarang atau provenance yang salah. |
| Hilangkan pemeriksaan diameter vs median/profil | A08/A09 mendeteksi pasangan finite tetapi salah. |
| Deadline menjadi inklusif, reserve dihapus, atau membandingkan nilai waktu absolut | T01/T03/T04 mendeteksi ±1 ms, overshoot atau wrap. |
| Hilangkan freshness window atau salin provenance default | A10/A12 mendeteksi timestamp stale atau snapshot copy kehilangan origin. |

Analisis mutasi yang bertahan untuk membedakan ekuivalensi dari gap tes. Gagal kompilasi tidak dihitung sebagai tangkapan. Jumlah fungsi Unity bukan target penerimaan.
