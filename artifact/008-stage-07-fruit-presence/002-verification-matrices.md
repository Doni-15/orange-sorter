# Stage 7 — Cakupan, risiko dan matriks verifikasi

Status **PLANNED / NOT RUN** untuk seluruh skenario Stage 7. Bukti regression Stage 6 saat ini 107/107 native, 107/107 ASan/UBSan, 16/16 mutasi dan 7/7 build pada eksekusi historis. File ini adalah matriks rencana. Setelah eksekusi, buat matriks aktual dengan kondisi awal, fault, hasil aktual, domain, bukti dan status acceptance untuk setiap ID, termasuk yang tertunda. [Rencana dan kontrak](001-plan.md) · [Bukti Stage 6](../007-stage-06-measurement-acquisition/final/README.md) · [Protokol empiris](003-empirical-protocol.md)

## Keterlacakan requirements

| ID | Requirement / invariant | Sumber | Skenario |
|---|---|---|---|
| R01 | Bedakan fruit, empty, ambiguous, invalid, timeout dan stale menggunakan range serta provenance sah. | Driver raw Stage 2, profil EC-01 Stage 5A, STD-TEST-02/03 | P01–P05, T01–T04, B01–B05 |
| R02 | Startup Unknown, arrival hanya setelah N observasi fruit yang berurutan dan satu event per cycle. | Roadmap Stage 7, STD-TEST-02/04 | P01, P06–P11, T02–T05, X07, H01–H02, B01–B04 |
| R03 | Exit hanya sesudah marker sah, debounce Empty, sekali untuk cycle yang sama. | Roadmap Stage 7 dan batas Stage 10/12, STD-TEST-04 | X01–X08, T02–T05, H01–H02, B01–B04 |
| R04 | Gunakan freshness, sequence, cutoff, reset, rollover dan state/edge yang eksplisit. | STD-TEST-03/05 | P07, P10–P11, X03, X05–X08, T01–T06, H01–H02 |
| R05 | Satu owner HC-SR04, ping terpisah sesuai idle guard pada raw/batch/fault. | Stage 2, `SizeSensor`, SystemConfig, STD-TEST-05 | S01–S07, H03, B05 |
| R06 | Data fisik tidak disimpulkan dari fixture; absence, jam/landing dan risiko timing terbuka. | PAS, STD-TEST-07, Stage 5B, Stage 10/17 | X05–X06, S06–S07, B01–B05 |
| R07 | Tanpa efek samping pada aktuator, counter, classifier/cloud, Stage 1–6 atau BOM. | Baseline dan scope Stage 7 | S06, H04–H05 |
| R08 | Oracle independen, test double ketat, sanitizer, mutasi, regression dan gate evidence. | STD-TEST-01 sampai STD-TEST-08, STD-ARTIFACT-01 | H01–H05, M01–M11, B01–B05 |

## FMEA ringan

| ID | Failure mode / efek | Prioritas | Mitigasi dan bukti | Sisa risiko |
|---|---|---|---|---|
| F01 | Timeout, sensor lepas atau stuck ECHO diperlakukan sebagai ruang kosong, sehingga exit palsu dapat memicu pencatatan atau release berikutnya. | Tinggi | Status raw strict, timeout memutus streak, latch dipertahankan. P04, X05–X06, S03, M02. | Raw tidak membedakan penyebab timeout; diagnosis perangkat tahap integrasi. |
| F02 | Dua caller melakukan ping berdekatan atau phase handoff memakai evidence lama. Echo tumpang tindih bisa menghasilkan state salah. | Tinggi | Single owner, guard setelah raw/batch return, invalidasi sebelum Stage 6. S01–S07, M09–M10. | Scheduling target, jitter dan interferensi akustik diuji bench/Stage 10. |
| F03 | Replay/duplikasi, tick lambat, rollover dan cutoff salah mengisi streak atau menduplikasi edge. | Tinggi | ID, usia, gap, hold latches dan modulo eksplisit. T01–T06, X07–X08, H01–H03, M03–M08. | Clock loss/reboot memerlukan sesi baru. |
| F04 | Bola memantul, buah bergeser, dua buah atau benda asing menyerupai buah/empty. Salah deteksi bisa mencampur hasil satu pengukuran. | Tinggi | Jendela terpisah, debounce, marker sebelum exit. P03, P08–P09, X04, B01–B04. | Satu transduser tidak memberikan identitas, hitungan, bentuk objek atau kepastian landing. |
| F05 | Profil salah, rentang overlap, asumsi d0 atau sintetik dipakai fisik. | Tinggi | Tolak profil invalid, tanda origin, profil sama dengan Stage 6 di boundary komposisi, jendela kosong diverifikasi mandiri. P02–P05, S06, B01–B05, M11. | Mounting, temperatur dan kaitan diameter dengan pulse berubah antar unit. |
| F06 | Blocking pulse/batch menunda update sehingga bukti terlalu tua atau jam terdeteksi terlambat. | Tinggi | Status fresh terpisah, long gap memutus streak, tidak ada catch-up. T03–T05, S02–S07. | Native bukan pengukuran waktu ESP32. Gate Stage 10 untuk timing dan interlock. |
| F07 | Permukaan buah menghasilkan no echo; jendela empty tidak stabil karena dinding, suhu atau pantulan. Chamber yang sudah kosong tetap latched. | Tinggi | Fail safe, laporkan raw status, jangan mengendurkan timeout jadi Empty. B01–B05. | Dapat memblokir auto mode dan acceptance fisik jika jendela tidak terpisah. |
| F08 | Sebuah edge dibaca ulang oleh caller atau terjadi recovery setelah reboot tanpa melihat buah sesungguhnya. | Sedang–tinggi | Event edge-only, reset/reboot yang eksplisit, episode berbeda dengan identitas fisik. X07–X08, H01, M08. | Penanganan persisten dan idempotensi log/counter milik tahap berikutnya. |

## Skenario yang direncanakan

Seluruh baris di bawah **NOT RUN**. Domain T = native tracker, D = native driver/sampler, I = integrasi native, V = statis/build; domain B (bench) berada di [protokol empiris](003-empirical-protocol.md). Evidence yang harus disimpan berupa test name dan trace input/edge, GPIO+clock trace untuk D/I, serta command, exit/result log dan checksum untuk V.

| ID | Domain | Kondisi awal dan input/fault | Oracle independen / expected |
|---|---|---|---|
| P01 | T | Startup Unknown. Berikan urutan noise, lalu N Empty atau N Fruit dalam sesi yang terpisah. | Tetap Unknown selama evidence belum cukup; Empty tanpa event; Fruit startup satu Arrival dengan label observasi, tanpa timestamp kedatangan buatan. |
| P02 | T | Profil sah. Uji tepat di bawah, tepat pada dan tepat di atas keempat endpoint, serta di bawah/pada/di atas batas rating `HardwareConfig`. | Oracle tabel interval inklusif dan celah ambiguous. Di luar rating Invalid. |
| P03 | T | Gunakan nilai di antara jendela, di antara rating minimum dan jendela buah, dan di atas jendela kosong. | Ambiguous, streak putus, latch tetap, tanpa transisi yang dikonfirmasi. |
| P04 | T | `Ok` dengan NaN/±Inf, -0, nilai negatif, float ekstrem. Uji semua error enum, enum invalid dan timeout membawa nilai yang tampak Empty/Fruit. | Hanya status `Ok` dan nilai finite dalam rating bisa masuk jendela. Timeout tetap kategori tersendiri. |
| P05 | T | ID profil nol, origin Unspecified/Provisional/Physical dan enum invalid, d0/alpha invalid; jendela overlap, touch, terbalik, degenerat dan endpoints nonfinite. Count nol, gap < minimum, usia/gap nol atau ≥2³¹. | Konfigurasi ditolak; Unknown, tanpa event/izin release; batas inklusif kebijakan yang sah tetap diuji. |
| P06 | T | Stable Empty panjang, kemudian N−1, N dan >N Fruit; stable Fruit panjang. Uji count 1 serta count maksimum yang didukung oleh tipe. | Tidak ada edge sampai sampel ke-N. Tepat satu Arrival, tanpa overflow streak. |
| P07 | T | Selipkan Invalid, Timeout, Ambiguous atau Stale di tiap posisi seq debounce arrival dan exit, termasuk tepat sebelum konfirmasi. | Prefix rusak; perlu N observasi cocok baru. No-sample tanpa elapsed gap tidak dihitung sebagai sample/fault. |
| P08 | T | Trace sintetis near threshold di kedua tepi Fruit dan Empty, termasuk perubahan arah cepat. | Hanya N cocok consecutive membentuk edge; celah hysteresis selalu memutus streak. |
| P09 | T | Trace sintetis buah bergeser/memantul, sesaat keluar jendela, kembali Fruit, kemudian release sah. | Latch tidak menduplikasi Arrival; noise sementara tidak menghasilkan Exit. |
| P10 | T | Sampel valid lalu call dengan ID duplikat, time yang sama, ID mundur, atau timestamp lama pada ID baru. | Stale; replay tidak memenuhi debounce. ID cacat timestamp yang sudah dipakai tidak dapat digunakan lagi. |
| P11 | T | ID melompat, payload baru valid, lalu N−1 valid berikutnya. | Gap sequence putus streak. Observasi baru yang sah hanya mulai streak berikutnya. |
| X01 | T | Normal Unknown → Empty → Fruit; marker untuk cycle yang benar; N Empty post-marker. | Tepat satu Arrival dan satu Exit dengan ID serta provenance yang sama. View selalu tanpa event. |
| X02 | T | Empty stabil tanpa Arrival. Marker diajukan di Unknown dan Empty dengan ID apa pun. | No Exit, marker ditolak. |
| X03 | T | Occupied lalu Empty sebelum izin. Coba marker dengan ID salah, marker saat live evidence stale, dan ulang marker sah. | `UnexpectedEmpty` dan latch, tanpa Exit. Marker rusak ditolak. Duplikat marker tidak mengulang episode/streak. Evidence Fruit baru memulihkan otorisasi. |
| X04 | T | AwaitingExit. N−1 Empty → Fruit → N−1 Empty → Nth Empty, ulang Empty. | Tepat satu Exit sesudah streak terakhir. Tidak ada edge karena temporary clear. |
| X05 | T | AwaitingExit setelah buah terdeteksi. Inject timeout, disconnect tersimulasi, invalid, dan gap panjang; lalu recover dengan N Empty sah. | State latched sampai recovery post-marker; satu Exit pada kondisi sah. |
| X06 | T | Jam sintetis, Fruit berlanjut melewati banyak periode atau sinyal Ambiguous/Timeout berulang. | Tetap AwaitingExit, tidak ada reset tersembunyi, gerakan, atau Exit karena elapsed time. |
| X07 | T | Setelah Exit, replay edge-producing sample, baca view berulang, jalankan cycle berikutnya. | Satu edge per transisi, cycle berikutnya punya ID baru. |
| X08 | T | Reset saat Occupied atau AwaitingExit. Observasi pra-reset diantarkan terlambat, restart data sesi baru. | Jangan emit Exit/Arrival dari reset/replay; Unknown, no arm. Setelah bootstrap evidence baru dapat menghasilkan cycle baru. Reboot menandai sesi baru. |
| T01 | T | Age 99/100/101 ms, future timestamp dan selisih ≥2³¹ ms termasuk jalur view. | Usia batas diterima, lewat batas atau tak terurut stale. |
| T02 | T | Captured gap 60/61/62 ms. Sampel setelah release marker pada −1, sama tick dan +1 ms, tanpa melanggar guard capture pada fixture. | 60 ms gagal check interval. Hanya capture setelah marker bisa menghitung Exit. |
| T03 | T | Gap 199/200/201 ms, view setelah lama tidak ada sample, kedaluwarsa di tengah streak. | Gap >200 memutus streak. State latched dipisahkan dari evidence hidup; observation baru dapat mulai streak, tanpa carry-over. |
| T04 | T | `millis` rollover untuk age, gap, reset dan marker. Ping ID/cycle ID MAX→1, zero dan serial half-range. | Domain modular tetap sesuai tabel, angka nol tidak diterbitkan. Replay sebelum wrap tetap ditolak. |
| T05 | T/I | Capture tertunda, pause/resume saat Stage 6, lakukan juga pause berjarak < max gap, dan inject sampel pra-pause. | Evidence/streak lama batal terlepas dari durasi pause. Latch/cycle/arm bertahan, tetapi tidak ada event dari replay. |
| T06 | T | Short trace exhaustive dari startup, state stabil, atau arm. Gabungkan fault+rollover, gap+ambiguous, reset+replay. | Cocok dengan oracle jejak edge dan invariant lintas interaksi. |
| S01 | D | Setup sensor. Poll pada 60.999/61.000/61.001 µs sejak return terakhir, serta startup. | Tepat satu TRIG saat due, tidak ada perubahan GPIO atau optional sample saat belum due. |
| S02 | D | Poll berulang dan delayed invocation dengan banyak periode lewat; ECHO cepat atau tepat timeout. | Tidak ada catch-up. Guard terukur dari return, termasuk durasi pulse. |
| S03 | D | `pulseIn` timeout, stuck HIGH dan LOW, raw gagal sebelum atau sesudah ECHO, recovery. | Status sesuai driver; time trace menegakkan 61.000 µs setelah return, tanpa sampel lama. |
| S04 | D | Rollover `micros` pada guarded poll dan rollover `millis` untuk capture, termasuk timeout. | Perbedaan modular, tanpa early ping. Stamp dari waktu selesai. |
| S05 | I | Raw → batch → raw dan batch → batch. Return sebelum ping, pada ping pertama/terakhir, normal dan timeout. | Semua adjacent TRIG mengikuti idle guard setelah operasi selesai. Batch pertama memakai guard driver tanpa wait ganda, trace idle total diperiksa. |
| S06 | I | Stage 6 dengan adapter pada sampler nyata plus profil synthetic sama. Gagal warna, gagal ukuran, deadline sebelum fase ukuran, lewat saat membaca ukuran, sukses; coba profil berbeda di boundary. | Warna gagal/deadline sebelum ukuran tidak memulai batch. Batch yang sudah mulai berakhir sendiri. No-overlap, guard return, profil konsisten, tanpa mengganti arti complete Stage 6. |
| S07 | I | Delayed calls dengan susunan raw dan batch, repeated failure, recovery. | Exactly one owner, raw NotDue tetap tanpa GPIO, nilai interval dan batas blocking dilacak terpisah. |
| H01 | T | Exhaustive jejak panjang 0–5 atas Fruit, Empty, Ambiguous, Invalid, Timeout dan Stale dari tiap state relevan. | Oracle kecil berbasis daftar prefix serta property per cycle, tanpa memanggil tracker untuk expected. |
| H02 | T | Seed tetap `0xEC010007`, 10.000 observasi synthetic dengan variasi integer waktu, jarak, error, ID, reset dan marker. | Cek invariant edge, freshness dan latency minimum; simpan seed/trace pada gagal. Pilih pasangan risiko tinggi termasuk timeout+rollover dan arm+replay. |
| H03 | I | Stress proporsional 1.000 operasi virtual mixed, fault/recovery dan wrap. | Bounded work per call, array/state tetap, tidak ada resource leak. ASan/UBSan pada native kompatibel, tanpa klaim cakupan penuh memori target. |
| H04 | V | Periksa diff, include/dependency graph dan link produksi. | Hanya dependensi source driver/config/model yang diperlukan. Tidak ada pemanggilan servo/counter/classifier/cloud. BOM, GPIO, topologi, OpenGL, Stage 1–6 tetap. |
| H05 | V | Jalankan regression dan build relevan. | 107 baseline dan tes baru lolos native/sanitizer, hasil build/log tersimpan terpisah. Wokwi tetap NOT RUN bila tidak dieksekusi. |

Gunakan fixture scripted yang memverifikasi trigger, pin, waktu dan ECHO consumption. Bandingkan catatan waktu dari shim dengan oracle eksplisit dalam µs, bukan fungsi due milik produksi. Jalankan `pio test -e native`, `bash scripts/verify_native_sanitizers.sh`, `pio run -e esp32doit-devkit-v1`, build env smoke 04 yang terdaftar dan `git diff --check`. Build/tes baru Stage 7 belum dijalankan pada planning.

## Mutasi terarah

| ID | Mutasi sementara | Skenario yang wajib mendeteksi |
|---|---|---|
| M01 | Konfirmasi pada N−1 / bypass debounce. | P06–P07, X04 |
| M02 | Timeout atau invalid diubah menjadi Empty. | P04, X05–X06 |
| M03 | ID duplikat, timestamp lama atau future dianggap fresh. | P10, T01–T02 |
| M04 | Penerimaan endpoint inklusif diganti eksklusif atau celah dihapus. | P02–P03 |
| M05 | Elapsed pakai perbandingan absolut yang rusak saat rollover. | T04, S04 |
| M06 | Streak tidak direset setelah long gap/release marker. | X03–X04, T02–T03 |
| M07 | Exit diizinkan tanpa marker atau dengan cycle ID lain. | X02–X03 |
| M08 | Edge diulang saat repeated sample/view atau reset. | X07–X08 |
| M09 | Guard dihitung dari ping start, tanpa post-failure idle, atau satu panggilan mengejar beberapa ping. | S01–S04, S07 |
| M10 | Bypass invalidasi evidence saat Stage 6 atau lupa rebase guard saat batch selesai. | T05, S05–S06 |
| M11 | Bypass pemeriksaan overlap/origin/profil konsisten. | P05, S06 |

Rekam hasil baseline, diff mutasi, exact command, exit code, nama test pemicu dan hash source yang dipulihkan. Mutant yang bertahan wajib ditelaah untuk gap atau ekuivalensi. Error kompilasi jangan dihitung sebagai keberhasilan deteksi perilaku.
