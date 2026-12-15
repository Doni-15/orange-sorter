# Stage 8 — Requirements, risiko dan matriks verifikasi

**PLANNED / NOT RUN** · Baseline historis Stage 7 native/ASan/UBSan 125/125. Saat eksekusi, catat actual behavior, evidence, domain, dan status untuk tiap ID. Pisahkan native synthetic, statis, build target, parity actual model dan empiris. [Rencana dan kontrak](001-plan.md) · [Baseline diterima](../008-stage-07-fruit-presence/final/README.md) · [Handoff tim AI](../../code_hardware/docs/07-model-integration.md#5-handoff-stage-8--paket-yang-diminta-dari-tim-ai)

## Keterlacakan

| Requirement | Invariant dan sumber | Skenario |
|---|---|---|
| R01 | Classification menerima attempt lengkap, current, coherent dan numerik sah, mengikuti Stage 5A/6. | I01–I09, V01 |
| R02 | Fail closed, output lama dihapus, dan model harus ready serta sesuai profil/versi menurut `IClassifier`. | I01–I11, F01–F03, F05–F08 |
| R03 | Rule Baseline deterministik, threshold tervalidasi, batas/overlap/gap eksplisit. PAS Tahap 1–2. | T01–T06, V01, E01 |
| R04 | Maturity dan kategori ukuran independen, explicit mm. Stage 8 tidak menentukan bin/grade milik Stage 9. PAS Tahap 3. | T01, T03, T06, V01–V02, E02 |
| R05 | RF lokal, tidak ready tanpa export yang sesuai, ID mentah divalidasi sebelum enum, tanpa confidence buatan. | F01–F09, V02, E03–E05 |
| R06 | Metadata dan preprocessing exact, parity prediksi 100% pada golden aktual. Scope kontrak AI dan STD-TEST-06/07. | F02, F04, F06–F09, E03–E05 |
| R07 | Isolation, regresi dan sanitizer, bukti integritas/pendokumentasian sesuai STD-TEST-01–08 dan STD-ARTIFACT-01. | I10–I11, V01–V03, E06 |

## Risiko dan failure modes

| ID | Failure mode dan akibat | Prioritas | Pencegahan dan bukti | Risiko residual |
|---|---|---|---|---|
| FMEA-01 | Replay, snapshot partial atau profil lama masuk sebagai hasil baru dan menyebabkan salah klasifikasi. | Tinggi | Gate attempt/status, timestamp/sequence, age dan cocok profil. I01–I09. | Caller harus mempertahankan sesi aktif; model data tidak memuat identitas fisik atau identitas sesi persisten. |
| FMEA-02 | Zero span, salah optical reference, saturasi atau echo/geometry tidak konsisten menghasilkan angka valid palsu. | Tinggi | Reuse validasi Stage 5A dan tolak NaN/Inf/clamp. I03–I08. | Drift cahaya, suplai dan echo fisik tetap menunggu 5B. |
| FMEA-03 | Kelas ambiguous pada boundary overlap dipaksakan menjadi Mentah atau ditentukan oleh urutan rules. | Tinggi | Validasi pairwise region, gap → Unknown, aturan endpoint tegas. T01–T06. | Region sederhana mungkin tidak cukup untuk kelas fisik. |
| FMEA-04 | Model salah, metadata tidak cocok, count/order/unit salah atau preprocessing berubah. | Tinggi | Versioned manifest, adapter fixed-shape setelah sign-off, feature parity Python, probe split. F01–F04, E03–E04. | Tidak ada model untuk pengukuran actual saat ini. |
| FMEA-05 | ID ekstrem mengalami narrowing ke kelas sah lalu dipakai route. | Tinggi | Validasi output integer asli, default Unknown/None, fixture diagnosa. F05, F07. | Generator actual perlu kontrak return yang diperiksa. |
| FMEA-06 | Fixture sintetis ikut image ESP32 atau data final bocor ke training/tuning. | Tinggi | Test-only model build, inspeksi binary/source filter, split manifest per buah. F09, V02, E06. | Audit provenance tergantung paket tim dan log data nyata. |
| FMEA-07 | Inference blocking memakai sumber daya melebihi budget, mengganggu scheduling saat terintegrasi. | Tinggi | Build dan ukuran resource terpisah, endurance native dan bench target. V03, E05. | Hard latency target dan orchestration Stage 10 belum terukur. |
| FMEA-08 | Ukuran menimpa kematangan atau classifier mengisi bin/grade lebih awal. | Tinggi | Domain independen, exhaustive 3×3, enum/routing default. T01, T06, V02. | Diameter sebagai fitur RF menunggu keputusan bersama. |

## Skenario yang direncanakan

| ID | Domain | Kondisi awal / input atau fault | Oracle dan expected |
|---|---|---|---|
| I01 | 8A native | Classifier ready. Measurement incomplete, status akuisisi error meski complete ter-set, kedua flags invalid sendiri-sendiri dan bersama. | `InvalidInput`, default output, backend tidak dipanggil. Uji semua kombinasi flag dan error yang relevan. |
| I02 | 8A native | Attempt mismatch, sequence nol, stale ID dari sesi lokal, timestamp start/finish tidak ada, capture di luar interval, wrap. | Gate menolak yang tidak cocok. Satu attempt valid di sekitar wrap lolos. Tidak mengklaim deteksi lintas reboot. |
| I03 | 8A native | NaN/±Inf, −0, nol, negatif, float max/min/subnormal pada raw distance dan diameter atau endpoint. | Table oracle finite/range, di luar domain fail closed. Validasi sebelum perbandingan yang rentan NaN. |
| I04 | 8A native | Rated range/chamber endpoint ± ULP, diameter plausible tetapi berbeda dari prediksi EC-01. | Pakai vektor matematik eksternal Stage 5A. Inkonsistensi ditolak, no fabricated valid label. |
| I05 | 8A native | RGBC zero/UINT16_MAX dan count tepat di bawah/pada/atas clipping digital, exposure/gain tidak cocok. | Fixture hitung clipping dari ATIME dan ADC; pastikan saturasi ditolak, data approved di bawah batas diuji. |
| I06 | 8A native | White/black sama, terbalik, nonvalid, Clear nol di dalam dan di luar domain. Fixture rasio RF dengan Clear nol. | Rule mengikuti kontrak helper yang sudah ada. Denominator nol/refs salah gagal. Fixture rasio menolak pembagi nol. RF aktual diuji menurut policy sign-off. |
| I07 | 8A native | Hitam putih dan count terpilih agar normalisasi menjadi pecahan tepat, serta input tepat di luar referensi. | Oracle hitungan rasional independen. No clamp, calibrated feature rule berbeda dari feature model. |
| I08 | 8A native | Profile ID nol/mismatch, origin Unspecified/Provisional/Physical/enum invalid vs fixture Synthetic, versi model/schema berbeda. | Origin fisik memerlukan paket 8B. Mismatch tidak menghasilkan keputusan atau invoke backend. |
| I09 | 8A native | `now` pada freshness deadline −1/0/+1, future capture, half-range dan rollover. Dua capture valid tetapi urutan salah. | Usia tepat batas diterima, di atas ditolak. Timestamp modular menurut oracle timeline integer 64-bit. |
| I10 | 8A native | Reuse output kotor yang sudah berisi bin/grade, success → error → success. Ulangi per error admission/model/feature. | Bersih di setiap return gagal. Sukses berikutnya tergantung input baru dan tetap tanpa bin/grade. |
| I11 | 8A native | Model/policy tidak ready dan output reuse. Profile setelah konfigurasi diubah dari sisi caller, input sebelum dan sesudah. | Snapshot konfigurasi tetap sesuai binding; output selalu reset, measurement tidak berubah. |
| T01 | 8A native | Fixture satu region per kelas, satu sampel per kelas ukuran. Cartesian product 3 maturity × 3 size. | Tabel sembilan pasangan label independen. Tidak ada route/grade pada kemenangan. |
| T02 | 8A native | Untuk tiap kanal, `nextafter` pada lower/upper, serta tepat 0 dan 1. | Lower inklusif, upper eksklusif kecuali 1,0. Oracle interval dari spesifikasi. |
| T03 | 8A native | Ukuran tepat di bawah/pada/di atas kedua cutoff dan kedua ujung domain, konfigurasi threshold terbalik/sama. | Dua cutoff internal inklusif pada kelas Sedang. Di luar domain Unknown. Konfigurasi invalid tidak ready. |
| T04 | 8A native | Region threshold terbalik/identik, NaN, <0 atau >1, overlap pada semua dimensi, atau bersinggungan pada satu dimensi saja. | Region degenerat dan overlap ditolak. Tepat di batas bersinggungan hanya satu match. |
| T05 | 8A native | Permutasi urutan region serta input di gap, cek `Unknown` dan percobaan konfigurasi overlap dengan urutan dibalik. | Label ditentukan region, bukan urutan. Gap gagal aman, overlap tidak memperoleh precedence. |
| T06 | 8A native | Exhaustive partisi RGB kecil yang mencakup kelas, gap dan batas, dikombinasi partisi diameter. Ulangi satu input di antara perubahan ukuran. | Rule maturity tidak berubah bila hanya size berubah dalam domain; classifier tidak mengisi `TargetBin` atau `BusinessGrade`. |
| F01 | 8A native | Model tidak tersedia, binding hilang, metadata kosong, model flag not ready, null backend. | `ModelNotReady`, `UNINITIALIZED`, output default, nol inferensi. |
| F02 | 8A synthetic | Model/schema/profile version mismatch, bundle metadata tidak cocok atau versi mutable/temporer. | Readiness menolak bundle tidak sah; diagnostik versi stabil. Model probe tidak dipanggil pada mismatch. |
| F03 | 8A native | Input valid tetapi di luar feature domain fixture, zero denominator atau invalid precision sebelum inference. | `OutOfDomain` dan default output; probe melacak nol panggilan. |
| F04 | 8A synthetic | Probe yang mensyaratkan fitur berbeda nilai, exact count/order, unit mm→cm, rounding yang dipatok fixture dan feature lookup yang independen. | Oracle fixture manual. Salah urutan/count/unit/preprocess terdeteksi. Tidak mengunci schema produksi. |
| F05 | 8A native | Output signed −1, 0, 1, 2, 3, −2, INT_MIN/MAX, 128, 255, 256, 257, 258, −256 dan extrema tipe lebar. | Cek sebelum cast. Hanya 0, 1, 2 menghasilkan klasifikasi sah. −1 adalah Unknown dan lainnya ditolak. |
| F06 | 8A synthetic | Fixture split pakai representasi aktual fixture, periksa ±ULP, exact threshold, precision/rounding. | Expected secara manual dari pohon kecil sintetis. Actual split RF diuji pada E04. |
| F07 | 8A native | Error backend setelah inference sukses dengan output reuse, lalu pulih. Ulangi input dengan model sama. | Deterministik, result salah tidak mewarisi label, counter pemanggilan probe sesuai kesiapan dan validitas. |
| F08 | 8A native | Input sama, RF fixture dan rule bersama, semua kategori size. Simpan measurement byte/field snapshot sebelum dan sesudah. | Read-only measurement, output kategorisasi sendiri-sendiri, keduanya tanpa target bin, actuator, counter atau telemetry. |
| F09 | 8A statis/build | Pastikan fixture/model sintetis tidak ada di artifact ESP32. Build tanpa generated RF. | Filter/link map dan symbol/fixture checks. Tidak ada backend fallback yang memberi label produksi. |
| V01 | 8A native | Seed tetap `0xEC010008`, minimal 10.000 input acak terstratifikasi seed yang mencakup numeric extremes, ready/invalid, stale+profile mismatch dan fault/recovery. | Independent partition oracle di tiap panggilan, log seed dan input bila gagal. Cakupan risk-based, bukan klaim semua input fisik. |
| V02 | 8A statis/build | Audit dependency/call graph, input const, konfigurasi filter, scope dan link map. | Tidak ada side effect servo/cloud/counter. Source chain Stage 1–7 tetap, production firmware build sukses. |
| V03 | 8A native/sanitizer | Full regression + repeated inference stress pada fake backend dan komposisi `classifyCurrentAttempt`, termasuk fault/recovery. | 125 baseline tetap lulus plus tes baru, pengujian host ASan/UBSan tanpa kasus bocor yang terdeteksi. |
| E01 | 8B empiris | ≥9 jeruk warna (3 per kelas, ≥10 raw exposure/pengukuran), kondisi beragam, profil optik Stage 5B. | Bukti asal threshold dan 1 kasus salah klasifikasi aktual beserta mitigasi. Kalibrasi tuning dipisah dari data validasi/resmi. |
| E02 | 8B empiris | ≥9 jeruk dengan ukuran bervariasi, caliper dan kondisi keandalan EC-01. | Ukuran/ketidakpastian, batas category dan domain berdasarkan pengukuran serta kode versi; tidak mengubah maturity rule. |
| E03 | 8B actual model/static | Paket versi, checksum, tipe, generator, feature count/order/unit, policy invalid, profile compat. | Manifest dan approval sejalan. Dipastikan input desktop dan build ESP32 memakai definisi yang sama. |
| E04 | 8B actual model native | Golden raw → expected Python features → prediction termasuk split asli yang dapat dicapai tepat di bawah/pada/atas, precision, domain invalid, diameter unit jika digunakan. | Feature parity dengan toleransi yang disahkan per fitur, prediction parity exact 100%. Simpan semua mismatch dan bukti provenance. |
| E05 | 8B build/target | Ukur resource model aktual serta repeated inference dengan target dan konfigurasi sama. | Flash delta, RAM dan latency dilaporkan terpisah. Penuhi budget yang kemudian disahkan. Bench hanya dengan izin terpisah. |
| E06 | 8B statis/empiris | Audit calibration/training/validation/final 30 per buah dan sesi, metadata real vs synthetic. | Tidak ada leakage. Accuracy dan confusion matrix pada 30 jeruk tetap milik evaluasi resmi, tanpa menggunakan data itu untuk tuning. |

## Targeted mutation plan

Jalankan baseline hijau, mutasi satu titik pada salinan sementara, bukti gagal karena assertion, pulihkan dan periksa checksum. Mutant yang bertahan dianalisis untuk coverage gap atau ekuivalensi. Compile failure tidak dihitung sebagai test membunuh mutasi.

| ID | Mutasi | Synthetic 8A | Actual 8B |
|---|---|---|---|
| M01 | Bypass readiness dan backend invoke ketika unavailable. | F01–F02 | E03 pada model bound/unbound. |
| M02 | Anggap `complete` atau salah satu flag cukup. | I01 | Uji regresi shared guard. |
| M03 | Salah operator threshold atau domain. | T02–T04 | E01–E02 memakai cutoffs aktual. |
| M04 | Prioritas first match atau abaikan overlap/gap. | T04–T05 | E01 menggunakan region empiris. |
| M05 | Unknown → Mentah. | T05, F05 | E04 pada reject jika schema aktual mendukung. |
| M06 | Admit invalid model output atau validate sesudah narrowing. | F05, F07 | Model pembungkus actual boleh di-fault-inject pada tipe return yang sah. |
| M07 | Tukar urutan fitur atau ubah feature count. | F04 probe berurutan | E03–E04 dengan schema dan golden actual. |
| M08 | Bypass preprocessing atau ubah rounding di split. | F04, F06 | E04 dengan converter dan split actual. |
| M09 | Salah konversi mm/cm. | F04 fixture size | E04 wajib hanya jika schema menerima fitur dengan konversi itu. |
| M10 | Pertahankan output lama, atau isi grade/bin dini. | I10, T06 | Regresi lintas kedua classifier. |
| M11 | Abaikan provenance/schema version. | I08, F02 | E03–E04 pada paket aktual. |
| M12 | Izinkan replay/expired, salah selisih rollover. | I02, I09 | Regresi admission. |

Coverage gap yang diketahui meliputi model/preprocessing actual, kalibrasi optik dan ukuran riil, overlap maturity fisik, biaya inferensi embedded serta scheduling dengan gate Stage 10. Synthetic passing hanya dapat mendukung acceptance lokal 8A. [Acceptance dan risiko](001-plan.md#acceptance-dan-handoff)
