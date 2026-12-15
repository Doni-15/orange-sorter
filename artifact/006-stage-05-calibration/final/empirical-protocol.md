# Stage 5B — Usulan protokol kalibrasi empiris

12 Desember 2026 WIB · Codex · **PENDING_PHYSICAL_VALIDATION**. Protokol dan ambang engineering di bawah adalah usulan. Eksekusi, flashing, pemberian daya dan gerak fisik menunggu izin bench. [Gate 5A/5B](../001-plan.md#urutan-kerja-dan-gate) · [Skenario P01–P09](../002-verification-matrices.md#skenario-stage-5b)

## 1. Preflight dan keselamatan

1. Cocokkan BOM, rail, pin dan polaritas terhadap wiring pin-by-pin yang diterima. Pastikan kedua suplai dicabut ketika mengubah wiring. Lepas horn S1/S2 dan amankan mekanisme. Cocokkan rating charger, kabel, terminal dan bukti proteksi arus berlebih/korsleting adaptor. Hentikan sebelum energize jika proteksi belum dapat dibuktikan. Verifikasi proteksi lewat dokumentasi dan prosedur aman yang disetujui. Jangan membuat korsleting, overload, hard-stop atau stall sebagai metode uji. [Baseline daya](../../../PROJECT_BASELINE.md#2-hardware-baseline--locked) · [Wiring final](../../005-wokwi-assembly-reference/final/wiring-guide.md)
2. Saat tak bertegangan, periksa polaritas kapasitor dan rail, pemisahan rail positif, common ground, resistor pembagi 1,2 kΩ/2 kΩ dan tidak adanya jalur langsung 5 V ke GPIO18. Setelah izin daya, ukur Rail B tanpa beban dengan polaritas benar dan mode nominal 5 V, bukan fast charge. Dengan GPIO ECHO terlepas, cek node divider dengan alat yang mampu menangkap pulsa dan batas level yang berlaku pada ESP32; catat peak dan noise. Tegangan nominal divider 3,125 V pada 5 V merupakan hitungan, bukan angka ukur. Cabut kedua sumber sebelum memasang kembali node GPIO.
3. Jalankan smoke berurutan setelah izin flashing. Gunakan boot/heartbeat 01, scan I²C 02 dan raw 03/04. Catat cold boot GPIO5 saat suplai sensor menyala dan saat urutan power normal diulang. Periksa ACK TCS, ECHO dan reset. Gunakan 06/07 dalam mode disarmed pada boot, horn dilepas serta scope pada PWM. Ukur first pulse yang mungkin dipengaruhi state LEDC. OLED dan smoke 08 berada di luar preflight MVP ini. [Prosedur smoke dan perintah arm](../../../code_hardware/docs/09-testing.md#1-separate-hardware-smoke-tests-testhardware)
4. Siapkan alat dengan ID, resolusi, pengecekan nol/referensi, satuan dan estimasi ketidakpastian: multimeter, scope/logic analyzer untuk rail, GPIO dan I²C, caliper/penggaris, pengukur sudut, termometer, video bertimestamp, dan lux meter bila tersedia. Jika cahaya hanya dapat dicatat sebagai kondisi terkontrol, sebutkan posisi/sumber tanpa membuat angka lux. Catat sumber daya, unit sensor, firmware, komponen aktuator, posisi dan rig. Hentikan uji saat ada reset, rail di luar kondisi yang disetujui, bau, pemanasan, binding, buzzing persisten, pulsa tak terkendali atau jig bergeser. Lepas daya sesuai prosedur dan simpan catatan abort.

## 2. Warna dan eksposur

1. Pasang hood dan LED sensor pada konfigurasi operasional. Kunci posisi target, sumber cahaya, ATIME dan gain per sesi. Catat suhu, lux atau kondisi cahaya, suplai, waktu sejak power-on dan lokasi target. Ukur white matte dan matte-black PVC dengan LED menyala. Rencanakan minimal 3 batch × 10 eksposur tiap referensi di kondisi nominal. Ulangi bila pose/lighting/exposure diubah. Plot count per kanal beserta varians dan headroom terhadap clipping efektif. Putih dan hitam merupakan referensi optik yang diukur pada rig dan exposure itu.
2. Gunakan mode batch software 5A setelah tersedia. Mulai dengan target stabil lalu stimulus perubahan optik yang aman, misalnya penggantian target/reflektansi dengan waktu terukur. Rekam jejak I²C dan clock, ENABLE off/on, STATUS AVALID dan RGBC dari tiap word. Karakterisasi waktu AVALID dan pergeseran frame berikutnya saat target berubah untuk memeriksa asumsi jendela 5A, serta uji delay terkontrol. Jika AVALID tidak rendah sebelum re-arm, tidak ada margin terukur atau trace ambigu, tandai blocker metode akuisisi. Jalankan fault/recovery hardware hanya melalui metode non-destruktif dengan izin. Simulasi atau trace dengan count tetap tidak bisa membuktikan pemisahan frame fisik. Simpan trace sebagai bukti eksternal jika fixture tidak mengekspor sampel individual.
3. Pilih minimal sembilan jeruk calibration, tiga per kelas Mentah/Setengah Matang/Matang. Catat ID, kondisi kulit, varietas bila diketahui, sumber label dan metode pelabelan independen dari hasil sensor. Gunakan tiga pengulangan nominal per buah sebagai usulan desain. Pertahankan sepuluh pembacaan integrasi per batch. Rekam tiap RGBC raw, rata-rata, hasil koreksi, waktu uptime dan semua kegagalan. Uji beberapa pose/rotasi aman serta kondisi cahaya/suhu sebagai variasi yang tercatat. Sekat sesi perubahan ATIME/gain sebagai profil baru yang perlu referensi ulang.
4. Laporkan min/maks, mean, standar deviasi, rentang antarulang dan tingkat invalid per kanal, buah, profil dan kondisi. Cari indikasi kompresi respons, pantulan spekular dan respons terhadap perubahan cahaya/target, termasuk jika count tetap di bawah limit digital. Data warna Stage 5 menjadi masukan tahap classifier. Kasus salah klasifikasi yang benar-benar terjadi diberi ID untuk analisis penyebab dan perbaikan pada tahap yang menjalankan classifier, sesuai PAS. Catat gagal ukur saat ini dengan log yang sama dan pertahankan dalam denominator.

## 3. Jarak dan geometri EC-01

1. Definisikan normal ramp dan titik referensi `P_ref` di dasar chamber. Ukur d0 dari muka transduser ke titik referensi sepanjang garis bidik model, dan α dari normal ramp, dengan alat ukur yang resolusinya tercatat. Ukur dudukan dan posisi buah relatif terhadap bidang sensor. Karakterisasi echo kosong secara terpisah. Pantulan kosong yang valid secara sensor dapat datang dari dinding dan berbeda dari d0 geometris. Gunakan target datar dengan jarak diketahui untuk memeriksa offset alat dan echo nominal secara terpisah. [Geometri EC-01](../../../simulasi_opengl/docs/GEOMETRY.md)
2. Pilih minimal sembilan buah dengan variasi diameter. Sebisa mungkin cakup tiga wilayah ukuran desain, termasuk dekat batas desain 60 dan 80 mm, tanpa mengunci threshold bisnis. Ambil diameter ground truth dengan caliper, nolkan alat, ukur bidang yang sesuai orientasi sensor serta sumbu terbesar/kecil yang relevan. Lakukan tiga pengulangan nominal per buah sebagai usulan dan catat operator, orientasi, bentuk dan cara agregasi. Usulan ground truth untuk perbandingan utama ialah rata-rata tiga pembacaan caliper pada bidang/pose yang dipasangkan. Laporkan sumbu lain dan selisih sebagai indikator oblate dan ketidakcocokan model bola.
3. Kumpulkan lima echo/batch dalam mm dengan cadence memenuhi 5A. Untuk discovery profil, gunakan raw smoke 04 pada cadence 500 ms atau mode capture yang telah disetujui, serta rekam lima jarak, durasi echo dan bad samples. Analisis offline dengan fungsi EC-01 independen, lalu verifikasi estimasi lewat overload 5A bila profil bench telah disetujui untuk evaluasi. Pilih kandidat jendela berdasarkan pemisahan distribusi echo buah dan echo ruang kosong, dengan mempertimbangkan noise dan resolusi. Bekukan jendela sebelum blok ulangan konfirmasi. Jika echo kosong tumpang tindih dengan domain buah, dokumentasikan blocker. Jangan menutupi overlap dengan memaksa diameter menjadi nol.
4. Catat suhu setiap blok, permukaan/posisi buah dan variasi ambient. Uji posisi nominal dan penyimpangan wajar yang telah ditentukan sebelumnya tanpa mengubah desain. Jangan mengoreksi kecepatan suara atau parameter d0/α dengan fitting bebas. Ajukan perubahan dengan besaran, ketidakpastian, pembanding dan dampak jika bias teramati. Hitung error bertanda `D_est − D_truth`, bias, MAE, error maksimum per buah, repeat range dan invalid rate. Laporkan distribusi per ukuran/pose serta statistik nominal dan robustness terpisah.

**Risiko residual echo.** Pada P05/P06/P08, simpan lima echo per batch beserta posisi relatif terhadap jendela, timeout dan keputusan valid/invalid. Periksa pengulangan saat buah berpindah pose, echo berada dekat batas, atau ruang kosong memantulkan sinyal dari dinding. Tiga echo di dalam jendela masih bisa merupakan multipath yang konsisten. Jika echo buah dan ruang kosong bertumpang tindih atau hasil berulang tidak stabil, catat sebagai blocker profil dan bandingkan dengan pembanding. Gunakan raw data dan kriteria 5B yang telah disetujui sebelum mengusulkan perubahan. Gate software tidak menambahkan threshold dispersi. [Templat sampel](templates/sensor_samples.csv)

## 4. Servo dan settling

1. Sesudah preflight dan izin gerak tanpa horn, jalankan 06/07 satu per satu. Mulai disarmed dan gunakan prosedur `ARM 0`, `CAL ARM 0` dan `DETACH` pada fixture yang sesuai. Ukur PWM yang diminta dan aktual, arah gerak dan sudut nyata tanpa horn/beban. Rekam channel, first pulse, orientasi, tegangan Rail B min dan respons attach/detach. Servo yang di-detach dapat bergerak dan gate belum terbukti tertutup.
2. Pemasangan horn dan gerak mekanisme memerlukan izin setelah daya dan endpoint diverifikasi tanpa horn. Daya mati saat pemasangan. Mulai pada jangkauan mekanis kecil yang telah disetujui, tangan di luar lintasan. Verifikasi S1 closed/open dan clearance model Ø90 mm, serta S2 W1/W2/W3 tanpa memaksa hard-stop. Ukur tegangan di distribusi dan di beban yang diperiksa saat gerak wajar tanpa uji stall. Jangan menggerakkan S2 saat gate terbuka.
3. Ukur waktu awal perintah sampai sudut fisik stabil memakai video atau alat ukur sudut, lalu waktu hold dari stabil hingga operator berizin melakukan release manual berikutnya. Verifikasi hold **1–2 s** sesuai PAS dan laporkan gerak halus, keterulangan, arah, clearance dan perpindahan setelah detach. `currentAngleDeg()` dan `isMoving()` dicatat sebagai status command. Pengukuran fisik menentukan settling. Tahap ini tidak menerapkan FSM, timing otomatis atau konfirmasi bin otomatis. [Laporan Stage 4](../../004-stage-04-actuators/002-implementation-report.md)

## 5. Penerimaan empiris yang dapat diuji

| Gate | Kriteria dan status nilai |
|---|---|
| BR-01 — Daya, wiring, boot | Lulus P01/P02 dengan bukti proteksi, rail sesuai baseline, divider/pin sesuai dan tanpa pulsa tak diinginkan saat disarmed. Review cold boot dan smoke. `V_load ≥4,75 V` adalah kriteria engineering yang sudah tercatat di AT-03, dengan bench masih tertunda. Catat instrumen dan uncertainty; cek batas maksimum sesuai rating baseline. |
| BR-02 — Eksposur dan warna | Seluruh sepuluh sampel per batch nominal terbukti baru dan berada di bawah clipping aktif. Referensi hitam dan putih lulus validasi dan dapat diulang. **Proposal** per kanal: span ≥ `max(1 count, 6 × max(SD_black, SD_white))` dan rentang nilai **rata-rata antarbatch** tiap referensi ≤5% span, dengan SD dari sampel referensi masing-masing. Verifikasi juga indikasi saturasi optik secara empiris. |
| BR-03 — Sampel warna | **PAS** minimal 9 jeruk dengan 3 per kelas dan 10 sampel pada setiap pengukuran. **Proposal** 3 batch nominal per buah, semua batch nominal valid. Variasi nonnominal dan hasil gagal dicatat. Evaluasi threshold/salah klasifikasi tetap kewajiban tahap classifier. |
| BR-04 — Ukuran | **PAS** minimal 9 buah ukuran bervariasi dan pembanding diameter. **Proposal** seluruh 9×3 batch nominal terjadwal valid, `abs(bias) ≤3 mm`, `MAE ≤5 mm`, error absolut rata-rata tiap buah ≤10 mm dan repeat range tiap buah ≤5 mm. Uji empty chamber minimal 10 batch dengan 0 diameter valid sebagai **proposal**. Kriteria ukuran fisik ini tidak berasal dari akurasi nominal HC-SR04 atau ketentuan dosen. |
| BR-05 — Gerak dan stabilisasi | **PAS** gerak halus dan hold 1–2 s. **Proposal** 3 kali per target dan arah pendekatan yang relevan, error sudut ≤2° terhadap endpoint mekanik yang telah disetujui, tanpa binding, reset atau kontak tak direncanakan. Ukur settled band secara independen dan tampilkan sudut/perintah/hold lengkap. Product setting endpoint/orientasi/timing tetap `CALIBRATION_REQUIRED` sampai Doni menerima bukti. |
| BR-06 — Audit data | Bukti setiap gate bisa diperiksa, raw data serta kegagalan tersimpan, ketidakpastian dan jumlah pengulangan dilaporkan, ID split tidak tumpang tindih. Variasi memakai pasangan kondisi yang berisiko, misalnya cahaya×kulit, pose×bentuk, suhu×jarak dan rail×gerak yang diizinkan. Jika kandidat profil diubah setelah melihat blok konfirmasi, bekukan versi baru dan ulangi konfirmasi pada blok yang belum dipakai. |

Kriteria usulan disetujui **sebelum** blok penerimaan. Semua percobaan terjadwal masuk denominator, termasuk timeout, clipping, invalid, abort dan percobaan ulang yang ditandai terpisah. Statistik error pada pasangan valid harus dilaporkan berdampingan dengan jumlah percobaan dan tingkat invalid. Sembilan buah tiap jenis uji adalah minimum tugas. Hasil tidak digeneralisasi ke semua varietas, bentuk, suhu dan kondisi lapangan. Gate gagal atau gap bukti menahan penerimaan 5B. [Matriks akademik AT-01–AT-07](../../../code_hardware/docs/09-testing.md#b-official-assignment--lecturer-module-test-matrix)

## 6. Pemisahan dataset

| Split | Tujuan dan aturan |
|---|---|
| `CALIBRATION` | Referensi optik, profil jarak dan pembandingan awal. Pisahkan blok penentuan profil dari konfirmasi profil beku. Jika buah warna dan ukuran sama, gunakan ID yang sama di dalam split. |
| `AI_TRAIN` | Training offline. Buah dan seluruh rotasi/pengulangannya hanya masuk split ini bila ditentukan demikian sebelum capture. |
| `AI_VALIDATION` | Evaluasi/tuning AI sesuai kontrak tim. ID buah, suara/warna berulang, sesi pemotretan objek yang sama tetap bersama. Dokumentasikan holdout dan versi model. |
| `OFFICIAL_FINAL_TEST` | Minimal 30 buah fisik baru, 10 per kelas, ditahan sampai pipeline dan profil dibekukan. Jangan gunakan untuk tuning/kalibrasi. Hitung invalid sebagai kesalahan pada evaluasi akhir. |
| `SYNTHETIC` | Uji software dan simulator. Pisahkan direktori, manifest dan laporan dari data fisik. |

Audit manifest berdasarkan ID buah stabil (tanpa data pribadi) dan provenance. Label diperoleh melalui kriteria/tim penilai yang disepakati sebelum capture. Catat perbedaan label dan resolusi. Data fisik disimpan hanya setelah izin dan tidak diganti dengan nilai simulator.

## 7. Templat pencatatan kosong

Salin header saat bench disetujui. Gunakan ID stabil untuk join. `at_utc` diisi dari alat pencatat yang waktunya diketahui, `uptime_ms` dari ESP32. Kolom tak diukur kosong, beri alasan pada catatan. `evidence_path` berisi path relatif atas log, foto berizin, scope, video atau manifest. Event abort juga masuk tabel batch dan log kejadian.

**`sessions.csv`** — konteks, alat ukur dan profil per run

```csv
session_id,at_utc,firmware_revision,hardware_unit_id,profile_id,operator_id,approval_ref,tool_ids,tool_resolution,estimated_uncertainty,d0_mm,alpha_deg,dmin_mm,dmax_mm,atime_hex,gain_x,light_condition,lux,temp_c,supply_a_v,supply_b_no_load_v,notes,evidence_path
```

**`fruit_truth.csv`** — pemisahan buah, ground truth dan label

```csv
fruit_id,split,block_id,maturity_label,label_method,label_dispute,pose_id,skin_condition,shape,cultivar,caliper_reading_index,caliper_axis,caliper_mm,ground_truth_mm,operator_id,evidence_path
```

**`batches.csv`** — satu baris setiap percobaan, termasuk gagal

```csv
session_id,batch_id,split,block_id,fruit_id,target_type,pose_id,repetition_index,repeat_of_batch_id,measurement_type,light_condition,lux,temp_c,rail_b_min_v,profile_id,expected_sample_count,observed_sample_count,status,error_code,uptime_ms,elapsed_ms,avg_r_count,avg_g_count,avg_b_count,avg_c_count,normalized_r,normalized_g,normalized_b,normalized_c,median_mm,estimated_diameter_mm,ground_truth_mm,signed_error_mm,count_in_denominator,evidence_path,notes
```

**`sensor_samples.csv`** — satu baris per exposure atau ping, diambil dari trace fisik bila perlu

```csv
session_id,batch_id,sample_index,trigger_at_us,capture_at_us,avalid_before_rearm,avalid_at_read,frame_trace_ref,r_count,g_count,b_count,c_count,effective_clip_count,echo_us,distance_mm,status,error_code,evidence_path
```

**`motion_and_events.csv`** — uji mekanik, rail dan kejadian abort/recovery

```csv
session_id,event_id,actuator,target,trial_index,horn_state,load_condition,direction,pwm_request_us,pwm_first_measured_us,pwm_steady_measured_us,angle_requested_deg,angle_measured_deg,settle_ms,stable_hold_ms,rail_b_min_v,rail_b_max_v,clearance_mm,reset_or_abort,observed_behavior,status,error_followup,evidence_path
```

Untuk penerimaan, tautkan setiap gate ke baris dan bukti mentah, serta catat status, parameter versi final, revisi, risiko dan keputusan persetujuan. Arsipkan hanya deliverable yang telah diterima sesuai STD-ARTIFACT-01. Stage 5A telah diterima lokal. Pengambilan data 5B masih menunggu izin fisik.
