# QA independen firmware lokal, aktuator, OLED dan diagnostik

14 Desember 2026, 16.22 WIB. Codex, kursi review independen. **Status lokal `FAIL — BLOCKING FINDINGS`** untuk cakupan ini. Baseline Git `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`, dengan implementasi `18r3` pada working tree. SHA-256 dari 73 berkas C++/header dalam cakupan area firmware ini cocok dengan `018/final/source`; `Secrets.hpp` dikecualikan. Perubahan hanya pada bukti QA 019.

Sumber kriteria meliputi soal resmi DOCX bagian A–E, `PROJECT_BASELINE.md` §§5–6 dan §§10A–13, kontrak firmware §3–7, traceability, roadmap Stage 5–18, serta snapshot 018 `README.md`, `START-HERE.md`, panduan operator dan acceptance. `requesting-code-review` dan `verification-before-completion` digunakan secara manual sebagai reviewer. Fixture mandiri memakai kode produk yang ada dengan shim I²C/GPIO/waktu native repo. Oracle keputusan rute, batas waktu, sampel dan CSV ditulis terpisah. Uji binding menyalin satu ekspresi adapter target secara eksplisit agar konversinya dapat direproduksi pada host.

## Putusan per requirement

| ID | Perilaku yang diperiksa | Hasil lokal dan batas bukti |
|---|---|---|
| QA-04 | Warna sepuluh eksposur, ukuran EC-01 dan status data, routing/Unknown/isolasi model, integritas akuisisi | **FAIL integrasi**. Sepuluh eksposur dengan rata-rata RGBC dan saturasi, konversi pulse/distance dan persamaan EC-01, timeout echo, sembilan kombinasi label/rute/grade, Unknown dan RF asli absent lulus pada host. ID yang diteruskan adapter aktual salah, profil fisik masih ditolak oleh akuisisi, dan pengukuran diagnostik dingin/interval ping gagal. Batas fisik, kinerja RF dan kalibrasi empiris tetap pending. |
| QA-05 | Arming fail-closed, urutan S2 stabil sebelum S1, kemampuan menyelesaikan siklus produksi, aktuator aman | **FAIL integrasi**. Default produksi terkunci `DISARMED`. Skenario lokal normal W2 berjalan dalam fixture, W1/W3 membeku mid-release pada timing konfigurasi produksi. Cold rehome terhenti oleh false fault dan belum mempunyai jalur operator yang dapat dieksekusi. |
| QA-06 | Injeksi fault, jam dan recovery, interlock serta penghentian | **FAIL integrasi**. Dalam host, arming tanpa bukti kosong ditolak, abort bersih membatalkan konfirmasi S1 dan false fault cold-start terbukti. Komposisi kehilangan data ping/health yang dibutuhkan supervisor, dan respons bench terhadap jam/stop tetap pending. |
| QA-07 | Incremental OLED satu transaksi per slot, no Wire ketika sensor sibuk, timeout restore dan recovery | **FAIL recovery**. Address/data split, preemption mid-pair, pengulangan alamat dan pemulihan timeout lulus pada host. Satu NACK membuat display produksi tidak pernah diperbarui lagi sepanjang 1.000 tick idle setelah bus pulih. Pengukuran ESP32, GDDRAM fisik dan coexistence warna/OLED tetap pending. |
| QA-11 | Menu `00`–`18`, `12S`, keselamatan, verdict/status/domain, ekspor dan isolasi | **FAIL**. Nomor menu, normal interlock, operator verdict, pemisahan RF sintetis/aktual, dashboard confirmation dan jumlah kolom/ID CSV tercakup secara lokal. Deadline dan serial batching dapat mengotorisasi S1 yang seharusnya terblokir. Warna dingin/interval size, replay/boot verdict dan format CSV juga bermasalah. Isolasi ELF menjadi hasil audit induk. |

## Temuan Critical

### S-01 — Konfirmasi servo kedaluwarsa masih mengeksekusi gerak

- **Requirement** QA-05, QA-11, STD-DIAG-01 §13 (timeout dan konfirmasi keselamatan eksplisit). **Source** `code_hardware/src/diagnostics/HardwareDiagnostics.cpp:330`–`353`, `:524`–`567`, `:990`–`1027`.
- **Sebab dan repro** `tick()` menerima baris dari Serial sebelum mengecek kedaluwarsa. Di prompt terakhir, `Y` langsung menjalankan callback dan berpindah fase sehingga pemeriksaan expired berlaku untuk fase baru. Di host, beri `Y` saat tepat `10 ms` setelah prompt terakhir pada konfigurasi timeout 10 ms. S1 menerima open dan containment tetap nol. Hasil serupa terlihat melewati rollover uptime. Selain itu satu burst `01\nY\nY\nY\n` diproses di satu poll dan menjalankan open sebelum operator menerima dan menjawab setiap prompt secara terpisah.
- **Ekspektasi dan dampak** Deadline eksklusif dan konfirmasi terpisah harus mengunci setiap gerakan. Efek aktual menyentuh callback penggerak aktual yang `begin()`-nya juga mengaktifkan PWM. Operator bisa memperoleh gerakan aktuator tanpa konfirmasi yang masih sah, termasuk dengan chamber/horn yang belum diperiksa. Ini berlaku pada jalur diagnostik yang dapat dibangun saat ini. Bukti host pada [safety-diagnostics.log](safety-diagnostics.log).
- **Remedi/regresi** Validasi usia dan preconditions per tahap sebelum dispatch, cegah input yang sudah di-buffer mengotorisasi prompt yang baru diterbitkan dan pertahankan prioritas abort untuk input yang siap bersamaan. Uji tiga konfirmasi segar terpisah, tepat batas, terlambat, rollover, burst, dan burst diikuti `00`, serta S2 untuk setiap rute. **Keyakinan tinggi** untuk dispatch host dan jalur adapter, efek gerak fisik belum diukur.

### S-02 — Adapter mengubah identitas attempt menjadi konstanta `1`

- **Requirement** QA-04, QA-05, Stage 10B identitas akuisisi, Soal A/Tahap 5 dan AT-04. **Source** `code_hardware/src/main.cpp:252`–`254`, `code_hardware/test/hardware/hardware_diagnostics.cpp:79`–`81`, `code_hardware/src/application/CooperativeAcquisition.cpp:32`–`61`, `code_hardware/src/application/OrangeSorter.cpp:514`–`523` dan `:558`–`562`.
- **Sebab dan repro** Kedua adapter mengembalikan nilai `bool` dari `start(profile)` sebagai `std::optional<uint32_t>`. Reservasi yang berhasil memberi token `1`, dan reservasi yang ditolak menjadi token `0` yang tetap engaged. Panggil dua percobaan nyata dari driver host. ID internal menaik, sedangkan nilai respons adapter tetap `1`. FSM menyimpan token pertama dan pada siklus kedua memasuki fault sensor sebelum selesai mengukur.
- **Ekspektasi dan dampak** Gunakan ID internal per percobaan dan kosong saat tidak ada reservasi. Setelah semua gate empiris ditutup, dua siklus efektif berturut-turut tetap tidak mungkin dengan adapter ini. Bukti [safety-sensors-oled.log](safety-sensors-oled.log).
- **Remedi/regresi** Kembalikan `activeAttemptId()` setelah `start` berhasil (atau ubah kontrak menjadi satu return value otoritatif). Uji adapter aktual lewat 15 siklus dengan ID berbeda, penolakan start, dan rollover `UINT32_MAX → 1`. **Keyakinan tinggi** pada ekspresi yang sama dan semantik FSM. Jalur produksi terkunci saat review.

### S-03 — Timing default membekukan gate sebelum terbuka pada W1 dan W3

- **Requirement** QA-05, QA-06, urutan Stage 10B, Soal Tahap 4–5 dan AT-04. **Source** `code_hardware/src/main.cpp:192`–`205`, `code_hardware/test/hardware/hardware_diagnostics.cpp:100`–`113`, `code_hardware/include/config/SystemConfig.hpp:52`–`56`, `code_hardware/src/application/OrangeSorter.cpp:174`–`182`, `:611`–`662`.
- **Sebab** Umur keputusan 1.000 ms dihitung sejak akuisisi selesai sampai akhir ramp S1. S2 rute ±35° perlu paling sedikit 17 interval ×15 ms (255 ms), dilanjutkan 200 ms settle dan paling sedikit 44 interval ×15 ms (660 ms) pada ramp S1 90°. Total batas bawah 1.115 ms, sebelum latensi driver, posisi aktual, kualifikasi presence dan overhead.
- **Repro dan dampak** FSM/driver asli dengan clock host 1 ms, profil sintetis dan tiga label. W1/W3 fault Interlock tepat pada umur 1.000 ms setelah open diterima. S1 berhenti di 70°, tanpa commanded-open atau exit. W2 lewat. Kontrol W3 dengan umur 2.000 ms melepas buah pada fixture. Sensor tidak bisa membuktikan landing atau efek mekanis pada posisi berhenti tersebut. [safety-motion.log](safety-motion.log).
- **Remedi/regresi** Tetapkan batas usia tahap dispatch dan selama release secara eksplisit terhadap timing/settling serta clearance yang telah divalidasi. Tambahkan invariant kemampuan semua rute pada profil, simulasi setiap rute pada keterlambatan terburuk, dan regresi stale/timeout/interlock sebelum mengubah parameter fisik. Angka 2.000 ms hanya kontrol isolasi sebab pada host. **Keyakinan tinggi** pada ketidakmungkinan timing konfigurasi sekarang, dinamika fisik pending.

## Temuan Important

### S-04 — Jalur arming/pemulihan yang didokumentasikan belum dapat dieksekusi dari target

- **Requirement** QA-04–06, QA-11 menu 15, STD-CAL-01, STD-DEPLOY-01, `START-HERE.md:201`–`214`. **Source** `code_hardware/src/main.cpp:277`–`290`, `:314`–`325`, `:402`–`408`, `ProductionApplication.cpp:117`–`153`, `FaultSupervisor.cpp:1200`–`1203`, `OrangeSorter.cpp:93`–`129`, `:735`–`780`, `application/detail/AcquisitionChecks.hpp:15`–`22` dan `code_hardware/test/hardware/hardware_diagnostics.cpp:55`, `:69`, `:116`–`129`, `:363`–`372`.
- **Sebab dan repro** Lock yang disengaja adalah timing terbuka, profil provisional, RF absent dan boot disarmed. Di luar lock aktual, entry point tidak menyediakan caller lokal untuk `requestArm()`, `sorter.begin()`, token notification, stop/recovery atau pengambilan bukti empty sebelum `begin()`. Syarat arm membutuhkan live empty, dan FSM belum memanggil callback presence ketika `running_==false`. Native app dengan seluruh booleans diisi, sudah 500 tick dan masih punya 0 sampel. Injeksi bukti empty secara eksplisit memberi izin tapi tidak menjalankan `sorter.begin()`. Bahkan jika tracker/model ditingkatkan, `CooperativeAcquisition` mengembalikan `ProfileNotAllowed` untuk `Physical`, sementara `OrangeSorter` produksi hanya mengizinkan `Physical`. Menu 15 terpisah memakai sampler default tanpa capture port dan acquisition control kosong; gate timing/kalibrasi di adapter selalu false. Konfigurasi yang tersedia menjaga menu current `BLOCKED`; promosi nilai saja tidak membuatnya runnable.
- **Dampak** Panduan operasional memberi titik panggil C++ dan daftar kondisi, tanpa jalur yang mencapainya. Handoff valid untuk boot disarmed, dengan pekerjaan software tambahan sebelum arming dan menu 15 dapat diuji. [safety-motion.log](safety-motion.log), [safety-sensors-oled.log](safety-sensors-oled.log).
- **Remedi/regresi** Definisikan probe presence read-only saat disarmed, sumber clearance lokal dan stop/pemulihan eksplisit. Pastikan satu lifecycle arming yang menghubungkan token ke begin/rehome. Promosikan dukungan profil fisik dengan provenance yang cocok saat gate disetujui; isolasi input synthetic dari jalur fisik. Uji komposisi target yang sama dari boot → sampel empty → arming lokal → rehome → siklus; uji V4, gate belum lengkap, pemulihan setelah stop, dan menu 15 dengan gate negatif/positif. **Keyakinan tinggi** pada wiring, runtime fisik belum diizinkan.

### S-05 — Cold rehome menganggap S2 sengaja detached sebagai fault hardware

- **Requirement** QA-05, QA-06, Stage 10B rehome berurutan/Stage 16. **Source** `code_hardware/src/application/ProductionApplication.cpp:98`–`99`, `code_hardware/src/application/FaultSupervisor.cpp:611`–`614`, `code_hardware/src/application/OrangeSorter.cpp:305`–`359`.
- **Sebab dan repro** Predikat guide fault aktif saat production armed, gate sudah attached, dan guide belum siap. Pada cold rehome, FSM baru akan attach S2 setelah memastikan S1 closed dan jeda aditif `200+300 ms`. Dengan port Synthetic, arm dengan live empty lalu mulai FSM secara eksplisit. Tick sesudah attach S1 menampilkan kode `ActuatorCommandFailed`, state `Fault`, S1 Closed dan guide detached.
- **Dampak** Menghubungkan arming saja tidak akan memulihkan boot produksi. Gagal sebelum mencapai Idle. [safety-motion.log](safety-motion.log).
- **Remedi/regresi** Bedakan “belum wajib attached” sesuai subfase rehome, “attach gagal”, dan “route hilang setelah siap”. Injeksi hilangnya PWM sebelum/selama/setelah attach dan healthy cold rehome. **Keyakinan tinggi**, memakai ProductionApplication, FaultSupervisor, FSM dan driver asli pada host.

### S-06 — TCS34725 sehat gagal pada cold menu 06 dan coexistence menu 08

- **Requirement** QA-04, QA-07, QA-11, STD-DIAG-01, kontrak TCS AVALID. **Source** `code_hardware/test/hardware/hardware_diagnostics.cpp:218`–`240`, `:257`–`276`, `code_hardware/src/hardware/ColorSensor.cpp:187`–`200`, `:207`–`243`.
- **Sebab dan repro** `begin()` menyalakan AEN lalu selesai sebelum eksposur pertama. Adapter langsung memanggil `readRaw`, yang menolak saat AVALID rendah. Adapter membaca `ReadFailed` sebagai alasan reinitialisasi. Tiap retest mengulang AEN dan memulai eksposur dari nol. OLED frame sudah dikirim **sebelum** adapter menginisialisasi TCS, sehingga full flush tidak memberi waktu untuk konversi pertama setelah AEN. Tiga pengulangan model sensor sehat gagal pada usia 420 µs. Driver yang sama langsung dapat membaca setelah menunggu tanpa reinit. Rata-rata 10× dan clipping lulus setelah startup stabil.
- **Dampak** Operator dapat menyimpulkan sensor/coexistence gagal pada satunya mode commissioning walau perangkat sehat. Smoke 03 menunggu interval baca berkala dan jalurnya berbeda. [safety-sensors-oled.log](safety-sensors-oled.log).
- **Remedi/regresi** Pisahkan pending exposure dari bus failure, tunggu AVALID dengan batas waktu yang disetujui sebelum percobaan raw, dan pertahankan state antar-tick. Uji initial conversion, delayed AVALID, NACK dan retest perangkat pulih. **Keyakinan tinggi** terhadap urutan dan model asesmen waktu, pengukuran fisik pending.

### S-07 — Satu NACK menghentikan output OLED produksi sampai reset

- **Requirement** QA-07, STD-I2C-01, AT-04/05 dan degradasi/pemulihan STD-TEST-04. **Source** `code_hardware/src/hardware/Display.cpp:452`–`458`, `:485`–`490`, `code_hardware/src/application/ProductionApplication.cpp:253`–`314`, `code_hardware/src/main.cpp:353` dan `:402`–`408`.
- **Sebab dan repro** NACK incremental menghapus `initialized_` sesuai kontrak driver sehingga shadow tetap kotor. Orkestrator melewati setiap update saat status false dan tidak menjadwalkan refresh/reinit aman. Setelah satu NACK, biarkan perangkat ACK pada 1.000 slot disarmed; nol transaksi tambahan dan previous pending tetap aktif.
- **Dampak** Satu glitch bus membuat OLED membeku, termasuk banner fault saat diperlukan. Proteksi bus/regresi warna masih terjaga oleh timeout restore pada test ini. [safety-sensors-oled.log](safety-sensors-oled.log).
- **Remedi/regresi** Gunakan status degraded yang dapat terlihat dan percobaan reinit terbatas dengan backoff pada kondisi yang diizinkan, lalu restage snapshot terkini. Uji address/data NACK dan pemulihan, bus permanen gagal, sementara sensor memerlukan bus dan fault saat layar unavailable. **Keyakinan tinggi** pada perilaku host, dampak fisik pending.

### S-08 — Supervisor tidak menerima metadata ping dan health di target

- **Requirement** QA-06, Stage 16 inferensi jam/echo dan sinyal fault lokal. **Source** `code_hardware/src/main.cpp:243`–`251`, `:311`–`325`, `code_hardware/include/application/ProductionApplication.hpp:34`–`42`, `code_hardware/src/application/ProductionApplication.cpp:76`–`103`, `code_hardware/src/application/FaultSupervisor.cpp:511`–`528`, `:615`–`647`.
- **Sebab/repro** Cek call graph callback presence produksi: pengukuran disalurkan ke FSM tanpa menyimpan `presencePingId`/`presenceSampleUpdated`, keduanya tetap default di objek readiness. Demikian pula `lastSizeError`, `lastAcquisitionError`, `cleanupFailed` dan `timingOverrunObserved` tidak ditulis oleh entry point. Ini adalah reproduksi statis dan terpisah dari status nilai gate.
- **Dampak** Supervisor tetap dapat menyimpulkan beberapa fault dari state/fault outcome; penghitungan streak per ping di cabang yang mensyaratkan bukti baru tidak pernah berfungsi pada entry point. Software dapat terlambat atau salah melabeli gangguan echo/jam. Tidak ada klaim bahwa FSM akan membuka gate dengan bukti echo yang invalid.
- **Remedi/regresi** Kirim metadata ping baru sekali ke supervisor melalui jalur single-owner; ikat hasil health dan cleanup ke gate/status nyata. Uji N ping invalid unik beserta duplikasi antar-tick, recovery setelah ping sehat, timing dan cleanup. **Keyakinan tinggi** pada absennya producer, waktu deteksi fisik pending.

### S-09 — Menu 07 tidak menegakkan interval ping antar-perintah

- **Requirement** QA-04, QA-11, kontrak firmware §3 dan Option A 61.000 µs. **Source** `code_hardware/test/hardware/hardware_diagnostics.cpp:243`–`254`, `code_hardware/src/diagnostics/HardwareDiagnostics.cpp:330`–`353`, `:909`, dan `code_hardware/src/hardware/SizeSensor.cpp:40`–`51`.
- **Sebab dan repro** Menu 07 langsung memanggil `readDistanceMm()`; API tersebut menyerahkan interval antar-ping pada caller. Dua perintah dalam satu buffer menghasilkan dua ping berurutan. Shim dengan ECHO 700 µs mencatat jarak trigger 812 µs.
- **Dampak** Echo sebelumnya dapat menghasilkan raw PASS palsu ketika commissioning/ramp pengukuran cepat. Jalur batch dan `UltrasonicSampler` memelihara guard terpisah. [safety-sensors-oled.log](safety-sensors-oled.log).
- **Remedi/regresi** Terapkan guard ke waktu nyata setelah hasil/cleanup, tunda sampel secara cooperatif, uji burst, timeout dan rollover timer. **Keyakinan tinggi** pada jadwal software, echo aktual pending.

### S-10 — Menu 14 memberi PASS tanpa menjalankan replay atau memeriksa timestamp

- **Requirement** QA-11, menu replay STD-DIAG-01, accepted operator guide §4B. **Source** `code_hardware/src/diagnostics/HardwareDiagnostics.cpp:250`–`252`, `:785`–`828`; `artifact/018-hardware-diagnostics-and-integration-prep/final/002-deployment-readiness-and-operator-guide.md:117`.
- **Sebab dan repro** Jalankan `14`. Diagnostic instance berkapasitas dua record disiapkan dan menolak record ketiga. Test melakukan peek record pertama serta cek overflow, lalu reset. Tidak ada dequeue atau replay, verifikasi urutan record kedua, maupun assertion preservasi timestamp. Host melaporkan `PASS`.
- **Dampak** Operator menerima PASS untuk kriteria replay dan preservasi timestamp yang tidak dieksekusi. Hasil unit suite Stage 15 terpisah tidak mengubah apa yang diuji perintah 14. [safety-diagnostics.log](safety-diagnostics.log).
- **Remedi/regresi** Tambahkan pengosongan FIFO melalui replay terisolasi dengan jam sintetis berbeda dan assert urutan, timestamp asal dan queue-empty. Jelaskan kapasitas probe. Uji mutasi urutan/timestamp terhadap verdict menu. **Keyakinan tinggi** pada cakupan kode, kapasitas/transport aktual tetap perlu pengujian.

### S-11 — Boot/bus self-check memberi PASS ketika TCS34725 wajib tidak merespons

- **Requirement** QA-11, commissioning boot/bus expected observation. **Source** `code_hardware/test/hardware/hardware_diagnostics.cpp:376`–`390`, `code_hardware/src/diagnostics/HardwareDiagnostics.cpp:861`–`872`.
- **Sebab dan repro** Predikat PASS hanya memakai hasil inisialisasi controller Wire dan latch disarmed. Beri snapshot controller sehat, kedua address NACK dan boot disarmed. Hasil `PASS I2C=1 TCS=0 OLED=0 DISARMED=1`.
- **Dampak** Tes bus lulus dengan TCS wajib terlepas, mengurangi keandalan summary mesin. OLED optional dapat tetap dilaporkan absent. [safety-diagnostics.log](safety-diagnostics.log).
- **Remedi/regresi** Jadikan ACK TCS prasyarat PASS pada konfigurasi terkunci; pertahankan status OLED deferred. Uji tiga kombinasi controller/TCS/OLED. **Keyakinan tinggi**.

## Temuan Minor

### S-12 — Ekspor CSV LF lolos parser umum dan tidak memenuhi terminator format yang dijanjikan

- **Requirement** QA-11 menu 16, kontrak RFC-4180 panduan operator, sembilan field. **Source** `code_hardware/src/diagnostics/HardwareDiagnostics.cpp:1265`–`1289`, `code_hardware/test/hardware/hardware_diagnostics.cpp:157`–`160`.
- **Sebab/repro** Output rows menulis LF langsung melalui Serial.print. Oracle CSV membaca 20 baris dengan lebar sembilan dan 19 ID benar, kemudian memeriksa terminator. Format dijanjikan CRLF. Dampak terbatas pada parser konsumen yang menerapkan terminator strict. [safety-csv-oracle.log](safety-csv-oracle.log).
- **Remedi/regresi** Gunakan CRLF dalam blok CSV dan regresikan byte level dengan quoted LF, CR, koma dan quote jika field menerima nilai tersebut. **Keyakinan tinggi** pada byte yang diemit engine.

### S-13 — Validasi diagnostik beberapa fixture lebih lemah daripada deskripsi

- **Requirement** QA-11 menu 06/12S/13, STD-DIAG-01 integritas verdict. **Source** `code_hardware/src/diagnostics/HardwareDiagnostics.cpp:644`–`666`, `:722`–`749`, `:752`–`782`.
- **Sebab/repro** Menu 06 hanya menguji validitas raw, sehingga port uji yang mengembalikan `Ok` tanpa `colorAvg.valid` diberi PASS. Adapter aktual saat ini meneruskan error rata-rata, jadi ini batas defensif tertutup oleh adapter saat digunakan normal. Observasi di menu hanya memperlihatkan Clear rata-rata. Menu 12S hanya memastikan sembilan rute routable dan memeriksa target/grade eksplisit untuk Matang+Kecil. Menu 13 menguji counter dan duplicate rejection, tetapi mengganti validasi CSV dengan `len > 20`. Ditemukan dengan test input batas untuk 06 dan pemeriksaan oracle test untuk 12S/13.
- **Dampak** PASS program diagnostik dapat bertahan pada regresi sebagian label, grade, atau field CSV. Sembilan kombinasi rute dinilai terpisah oleh QA dengan oracle eksplisit, dan seluruh kombinasi lulus. [safety-diagnostics.log](safety-diagnostics.log), [safety-sensors-oled.log](safety-sensors-oled.log).
- **Remedi/regresi** Uji output avg dan tampilkan per-kanal dalam kapasitas record, bandingkan sembilan hasil terhadap tabel referensi, serta validasi catatan CSV dan counter dari event yang sama. **Keyakinan tinggi** pada kelemahan coverage, terpisah dari kualitas data fisik.

## Cakupan menu dan batas verifikasi

| Menu | Bukti baru |
|---|---|
| 00 | Callback state-specific aktif pada abort software, menghapus konfirmasi S1. Fisik belum diuji, dan abort tidak mendahului baris sebelumnya di burst yang sudah siap. |
| 01–05 | Routing W1/pusat W2/W3/standby, urutan fresh prechecks dan Y/N/S di host. Batas waktu/burst gagal pada S1. Zaman pulsa dan proyeksi gerak tidak membuktikan posisi fisik. |
| 06–07 | Error dan valid raw-only, averaging TCS, timeout dan jarak ultrasound divalidasi pada driver host. Cold retest dan interval retest gagal. |
| 08 | Absen OLED menghasilkan SKIPPED, dan status pass menunggu Y. Model TCS cold menunjukkan false coexistence failure. Layout aktual belum terlihat. |
| 09–11 | Fixture memeriksa WiFi IP, timeout NTP dan uptime, persetujuan isolated device sebelum probe, status lokal sebelum Y dan penutupan probe. Tidak ada traffic jaringan. |
| 12, 12S | RF absent diblokir, sintetis dipisahkan. Paritas RF aktual belum tersedia. |
| 13–14 | Probe menu mengevaluasi self-test lokal. Coverage CSV payload dan replay menu terlalu sempit. |
| 15 | Status BLOCKED lokal benar untuk baseline. Jalur positive dengan model/clearance fisik belum tersedia pada adapter target. |
| 16 | 19 record + satu header, sembilan field per row dan ID benar. Terminator LF. |
| 17 | NACK TCS tidak mengubah overall PASS. Latensi probe, heap fisik dan high-impedance boot belum diukur. |
| 18 | Self-test `evaluateStateContainment`/remote bypass memberi PASS lokal. Stop fisik, jam, switch V4 live dan recovery aktual belum diuji. |

Domain yang dikesampingkan pada kursi review ini meliputi isolasi TLS, replay produksi melalui dashboard, keseluruhan ELF/build, Wokwi dan OpenGL. Area tersebut memerlukan bukti audit induk atau eksekusi eksternal terpisah. Pengukuran bench yang tetap diperlukan meliputi no-pulse boot, aktuator terpasang/berbeban dan cutoff suplai, settling mekanis, kalibrasi TCS/HC-SR04, coex bus pada ESP32 serta 15/30 buah fisik. Laporan ini tidak menyatakan landing fisik. No service credentials digunakan.

## Bukti yang dapat diulang

Dari root, jalankan `timeout 185 bash artifact/019-independent-final-qa/evidence/run-safety-review.sh`. Command memakai GCC 16.2.1, `-Wall -Wextra -Werror -Wshadow`, ASan/UBSan dan shim native. Tiga kompilasi exit 0. Test diagnostik, motion, dan sensor/OLED masing-masing exit 1 dengan 5, 3, dan 5 assertion gagal. Oracle CSV exit 1 khusus terminator. Tidak ada laporan ASan/UBSan pada replay tersebut. LeakSanitizer pada harness ini mengalami `fatal error` di bawah ptrace lingkungan eksekusi, sehingga skrip menetapkan `ASAN_OPTIONS=detect_leaks=0` sambil mempertahankan ASan/UBSan.

- [safety-diagnostics.cpp](safety-diagnostics.cpp) dan [hasil diagnostik](safety-diagnostics.log)
- [safety-motion.cpp](safety-motion.cpp) dan [hasil motion](safety-motion.log)
- [safety-sensors-oled.cpp](safety-sensors-oled.cpp) dan [hasil sensor/OLED](safety-sensors-oled.log)
- [safety-csv-oracle.py](safety-csv-oracle.py) dan [hasil CSV](safety-csv-oracle.log)

**Assessment** Tahan commissioning aktuator melalui firmware diagnostik 18r3 sampai S-01 diremediasi dan diuji ulang. Tahan arming produksi dan klaim deployment-ready setelah profil/RF ditambahkan sampai defect integrasi di sini diremediasi. Penerimaan build/disarmed dan seluruh gate kelistrikan/akademik dinilai menggunakan bukti domain masing-masing.
