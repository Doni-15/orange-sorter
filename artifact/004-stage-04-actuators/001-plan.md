# Stage 4 — Rencana implementasi aktuator S1 dan S2

> **Untuk pelaksana:** gunakan Superpowers lokal `executing-plans`, `test-driven-development` dan `verification-before-completion` setelah Doni menyetujui Stage 4. Checklist di bawah menjadi fallback Markdown.

**Tujuan.** S1 SG90 dan S2 MG996R menerima perintah eksplisit, membatasi sudut dan pulsa, melangkah melalui `tick(nowMs)`, lalu melaporkan state perintah dan kegagalan yang bisa diamati.

**Arsitektur.** Driver masing-masing memiliki servo dan state sendiri. Satu helper internal membatasi mapping sudut/PWM, langkah slew, dan verifikasi attach pada core terpin. Orkestrasi tetap pada pemanggil di stage integrasi.

**Stack.** C++17, Arduino-ESP32 3.3.12, PlatformIO `espressif32@8.0.0`, ESP32Servo 6.0.0 dan Unity. [Manifest](../../code_hardware/platformio.ini)

**Spesifikasi.** [Baseline MVP §§2–6 dan §9](../../PROJECT_BASELINE.md) · [Roadmap Stage 4](../../code_hardware/docs/10-development-roadmap.md#stage-4--non-blocking-servo-control-s1-sg90--s2-mg996r) · [Kontrak firmware](../../code_hardware/docs/06-firmware-contracts.md) · [Soal PAS bagian B dan C Tahap 4](<../../1. Soal-Proyek-Akhir-Semester-Penyortir-Jeruk-Berbasis-Cloud-FASILKOMTI-USU.docx>)

**Status `AWAITING_APPROVAL`.** 12 Desember 2026, WIB, Codex. Baseline `master` di `89e05c1a25a2f7be879b9d2321c39224c37d5be2`. Working tree memuat implementasi Stage 1–3 dan sinkronisasi dokumen sebelumnya. S1/S2 masih berupa kontrak tanpa file implementasi dan smoke 06/07 punya kontrol PWM manual sendiri. [Indeks progres](../README.md) · [Penerimaan Stage 3](../003-stage-03-display/003-local-acceptance.md)

## Scope dan batas

- Pertahankan metode publik dan enum di [GateActuator.hpp](../../code_hardware/include/hardware/GateActuator.hpp), [SortingActuator.hpp](../../code_hardware/include/hardware/SortingActuator.hpp) dan [ClassificationResult.hpp](../../code_hardware/include/models/ClassificationResult.hpp). Stage 4 menambah private state, driver dan verifikasi. Startup produksi tetap tanpa arm otomatis.
- Pertahankan REV D-S v1.2 EC-01, BOM 19 jenis, GPIO, rail positif terpisah dan common ground, dependency dan OpenGL. Catu servo mengikuti Rail B melalui terminal distribusi, sesuai prosedur daya terkunci. Stage 1–3 tetap `PARTIAL` dan source driver sebelumnya dilindungi.
- Tanggung jawab pemanggil mendatang mencakup memilih bin, menahan S1 tertutup pada `Unknown`/`None`, interlock S2 sebelum S1, dan jeda stabil PAS 1–2 detik. Stage 4 hanya menentukan kapan setpoint akhir telah diperintahkan. Kalibrasi endpoint, orientasi dan respons berbeban tetap Stage 5. Integrasi otomatis dan FSM di luar scope.
- Stage 4 planning hanya memakai review statis. Semua command test dan build di bawah merupakan rencana eksekusi. Pengujian fisik, flashing dan arm perangkat nyata memerlukan persetujuan terpisah. Horn tetap dilepas untuk validasi awal. Pengujian dengan horn terpasang menunggu prosedur kalibrasi dan hasil validasi daya yang disetujui.

## Konfigurasi dan rekonsiliasi PWM

Sudut mekanik mengikuti desain EC-01. S1 membuka ke luar dan S2 negatif mengarah ke kiri/W1. Sudut servo adalah koordinat pemetaan elektrik. Pulsa PWM adalah lebar high yang diminta dalam µs sebelum kuantisasi library. `currentAngleDeg()` melaporkan setpoint mekanik terakhir yang diperintahkan. Posisi fisik aktual belum teramati.

| Pemilik aktif | Parameter | Nilai saat review dan status |
|---|---|---|
| [Pins.hpp](../../code_hardware/include/config/Pins.hpp) | `kServoGateS1Pwm`, `kServoGuideS2Pwm` | GPIO 23, 19. `LOCKED` |
| [HardwareConfig.hpp](../../code_hardware/include/config/HardwareConfig.hpp) | `kServoPwmFrequencyHz` | 50 Hz. `LOCKED` |
| HardwareConfig.hpp | S1 `kServoS1MinAngleDeg` / `MaxAngleDeg`, `MinPulseUs` / `MaxPulseUs`, `InvertedMount` | 0° / +90°, 500–1500 µs, `false`. `CALIBRATION_REQUIRED` |
| HardwareConfig.hpp | S2 `kServoS2MinMechAngleDeg` / `MaxMechAngleDeg`, `CenterOffsetDeg`, `MinPulseUs` / `MaxPulseUs`, `InvertedMount` | −38° / +38°, 90° servo, 500–2500 µs untuk skala servo penuh, `false`. `CALIBRATION_REQUIRED` |
| HardwareConfig.hpp | `kServoS2ProvisionalW1Deg` / `W2Deg` / `W3Deg` | −35° / 0° / +35° mekanik. `CALIBRATION_REQUIRED` |
| [SystemConfig.hpp](../../code_hardware/include/config/SystemConfig.hpp) | `kServoRampStepDeg`, `kServoRampStepIntervalMs` | 2° per langkah, minimum 15 ms antar-langkah. `CALIBRATION_REQUIRED` |
| SystemConfig.hpp | `kServoSettleHoldMinMs` / `MaxMs` / `NominalMs` | 1.000–2.000 ms dari PAS, 1.200 ms nominal. Pemilik jeda adalah pemanggil pada integrasi. Durasi aktual `CALIBRATION_REQUIRED`. |
| SystemConfig.hpp | `kSerialBaudRate` | 115.200 baud untuk console smoke yang sudah ada. |
| Helper internal Stage 4 | Skala servo 0–180°, pembulatan ke µs integer | Skala pemetaan dari smoke 07. Nilai pulsa per bin dan batas pulsa efektif dihitung dari konfigurasi aktif. |

| Jalur yang diperiksa | S1 closed/open | S2 W1/W2/W3 |
|---|---:|---:|
| Smoke 06/07 saat ini, dihitung dari konfigurasi firmware | 500 / 1500 µs | 1111 / 1500 / 1889 µs |
| Referensi literal `geometry.json` | 500 / 1500 µs | 1110 / 1500 / 1890 µs |
| Tampilan `ServoState::currentPwmUs()` pada sudut target | 500 / 1500 µs | 1141 / 1500 / 1859 µs |

`Kinematics.cpp` menginterpolasi 1110–1890 µs pada rentang S2 −38° sampai +38° dari `simulation.json`, sehingga pada −35°/+35° ia menampilkan 1141/1859 µs. Sudut tersebut tetap dipakai langsung untuk transformasi mekanik. Ketiga angka yang berbeda sudah dicatat pada audit rekonsiliasi. Usulan Stage 4 adalah mempertahankan rumus smoke 07 sebagai pemetaan firmware provisional dan memakai helper yang sama di smoke serta driver. Mengadopsi pasangan angka OpenGL akan mengubah pulsa firmware tanpa bukti kalibrasi. [Geometry](../../simulasi_opengl/config/geometry.json) · [Simulation](../../simulasi_opengl/config/simulation.json) · [Kinematics](../../simulasi_opengl/src/mechanical/Kinematics.cpp) · [Audit rekonsiliasi](../001-stage-01-color-sensor/002-reconciliation-and-plan.md#keputusan-dan-pemilik-konfigurasi)

- S1 memakai fraksi `(mechanicalDeg - minDeg) / (maxDeg - minDeg)`. Inversi memakai `1 - fraksi`. Pulsa interpolasi memakai envelope S1. Dengan mount inverted, urutan pulsa closed/open menjadi 1500/500 µs dan makna closed/open tetap sama.
- S2 memakai `servoDeg = centerOffsetDeg + signedMechanicalDeg` dengan tanda dibalik jika inverted. Pulsa diperoleh dari `round(pulseMinUs + servoDeg / servoScaleDeg * (pulseMaxUs - pulseMinUs))`. Envelope efektif yang diturunkan untuk −38°/+38° adalah 1078–1922 µs saat ini. Inversi menukar pulsa W1 dan W3 tanpa mengubah target mekaniknya. Gunakan envelope efektif sebagai batas attach/tulis S2. Pertahankan envelope skala penuh sebagai sumber rumus.
- Validasi batas sudut mekanik, rentang skala servo dan envelope PWM sebelum attach atau tulis. Tolak NaN, infinity dan nilai di luar batas di jalur sudut manual. Semua batas dan target produksi berasal dari pemilik pada tabel.
- Laju perintah nominal `2° / 15 ms` sekitar 133,3°/s, konsisten dengan laju model OpenGL. `guide_settle_s=0.20` di simulasi adalah timing simulasi. Persyaratan PAS 1–2 detik tetap dilacak pada timing firmware untuk integrasi.

## Perilaku attach dan gerak

**Bukti dari versi terpasang.** Kedua salinan `ESP32Servo.cpp` dan `ESP32PWM.cpp` pada `.pio/libdeps/smoke_06_servo_s1/ESP32Servo/` dan `.pio/libdeps/smoke_07_servo_s2/ESP32Servo/` cocok byte-for-byte pada pemeriksaan `cmp`. `library.properties` menyatakan 6.0.0. Versi framework lokal dibaca dari `cores/esp32/esp_arduino_version.h`.

- `src/ESP32Servo.cpp:82–147` mengembalikan ID channel dari `attach()`. Nilai 0 dapat merupakan channel yang valid, dan juga dipakai path penolakan pin. `src/ESP32PWM.cpp:255–312,481–550` dapat mengatur `attachedState` walau HAL gagal. Pada jalur baru, `setup()` sudah mencoba route LEDC sebelum tahap `attachPin()` berikutnya. Panggilan kedua ke HAL dapat menolak GPIO yang sudah terdaftar pada panggilan pertama.
- `cores/esp32/esp32-hal-ledc.c:196–296` mendaftarkan pin dan channel ke Peripheral Manager. Duty awal dapat berasal dari register channel yang ada atau dari channel yang dipakai ulang. Cache default Servo pada `ESP32Servo.cpp:60–103` tidak membuktikan bentuk pulsa pertama. `ledcReadFreq()` mengembalikan 0 jika duty masih 0, jadi cek registrasi pin dan nomor channel lewat `perimanGetPinBus(pin, ESP32_BUS_TYPE_LEDC)` dan `perimanGetPinBusNum(pin)`. Batasi akses ke API core terpin tersebut di helper.
- `begin()` memvalidasi setpoint awal sebelum attach, menolak pin yang sedang dimiliki PWM lain tanpa mengambil alih, dan mengatur frekuensi sebelum attach. Setelah return channel nonnegatif, `attached()` serta registrasi pin/channel harus cocok sebelum `writeMicroseconds()` pertama dan penerbitan `Ok`. Perintah pertama dari aplikasi adalah close S1 atau standby W2 S2. Kegagalan membersihkan claim library miliknya, membatalkan target dan masuk `HardwareFault`. `Servo::writeMicroseconds()` dan `detach()` mengembalikan `void`. Driver memeriksa routing sebelum langkah dan sesudah detach, serta melaporkan status software. Bentuk pulsa, gerak dan posisi aman masih memerlukan pengukuran.
- `ESP32PWM.cpp:110–212` dapat berhenti di `while (1)` jika alokasi channel internal habis. Stage 4 membatasi pemilik PWM pada dua channel kebutuhan stage ini. Smoke juga memakai satu mode pemilik per pin. Tangani kegagalan attach yang kembali ke pemanggil. Alokasi PWM tambahan kelak harus mengaudit kapasitas dan potensi channel sharing sebelum integrasi.
- `begin()` pada aktuator sehat bersifat idempotent, termasuk saat bergerak. `detach()` membatalkan target dan timer, melepas routing yang dimiliki, dan mempertahankan setpoint terakhir untuk diagnostik. S1 masuk `Detached` jika cleanup teramati, atau `Fault` jika pelepasan gagal. S2 menghentikan `isMoving()` dan mengekspos fault lewat return command berikutnya. Setelah detach yang berhasil, command valid mengembalikan `NotInitialized` sampai `begin()` berhasil. Pemulihan dari fault memulai dari target awal provisional.
- Command valid sebelum init mengembalikan `NotInitialized`. `commandBin(None)` dan enum yang tidak dikenal selalu `AngleOutOfBounds` tanpa penulisan atau perubahan target, termasuk saat busy. Command ke target yang sama mengembalikan `Ok` tanpa reset jadwal. Saat S2 bergerak, target valid lain mendapat `Busy`. S1 memberi prioritas `commandClose()` saat membuka, membalik arah dari setpoint terakhir sambil mempertahankan batas interval. `commandOpen()` saat menutup mendapat `Busy`. Pola ini mempertahankan kemampuan pemanggil untuk meminta gate tertutup tanpa antrean dan tanpa kode pengambilan keputusan sortir.
- Clock slew dimulai pada `tick()` pertama setelah command dari idle. Hitung `uint32_t(nowMs - lastStepMs)` agar rollover normal tetap berfungsi. Setelah interval terpenuhi, tulis maksimal satu langkah menuju target dan catat `nowMs` aktual. Potong langkah terakhir ke jarak yang tersisa. Tick terlambat tidak mengejar backlog. `isMoving()` berhenti ketika setpoint akhir ditulis. Frekuensi 50 Hz menghasilkan periode sekitar 20 ms, sehingga update nominal 15 ms bisa terkumpul dalam satu frame. Smoothness mekanik dan jeda stabil harus dibuktikan di bench.

Pilih dua driver kecil dengan helper internal untuk validasi, attach dan aritmetika yang dipakai bersama. State gate dan pemilihan bin tetap di kelas masing-masing. Satu pemilik `Servo` per aktuator menghindari singleton dan alokasi dinamis untuk menyimpan servo. Penggandaan rumus ke harness mengulangi selisih saat ini. Inheritance atau framework motor menambah API tanpa kebutuhan dua aktuator ini.

## File pada implementasi mendatang

| File di `code_hardware/` | Perubahan yang direncanakan |
|---|---|
| `src/hardware/GateActuator.cpp`, `src/hardware/SortingActuator.cpp` | Implementasi seluruh metode kontrak, state per driver dan pembatasan command. |
| `include/hardware/GateActuator.hpp`, `include/hardware/SortingActuator.hpp` | Private Servo dan state timing/target/fault seperlunya, dokumentasi commanded angle dan batas bench. Signature, akses publik dan enum tetap. Gunakan satu instance per pin. |
| `src/hardware/detail/ServoMotion.hpp` | Helper internal `s1PulseUs`, `s2PulseUs`, verifikasi attach/detach dan langkah yang sama. Driver, test helper dan fixture memakai rumus yang sama melalui include internal. |
| `test/native/support/ESP32Servo.h`, `test/native/support/esp32-hal-periman.h`, `test/native/test_actuators/test_main.cpp` | Shim berstate dan tes Unity. Pisahkan flag library dari status routing HAL. Pertahankan fixture I²C/GPIO Stage 1–3. |
| `test/hardware/smoke_06_servo_s1.cpp`, `test/hardware/smoke_07_servo_s2.cpp` | Startup disarmed, kontrol normal memakai driver produksi dan pelaporan failure. Pertahankan komando sudut manual pada mode kalibrasi terpisah. |
| `platformio.ini` | Tambahkan dua source pada filter native dan driver masing-masing ke smoke 06/07. Board, environment produksi, dependency dan versi tetap. |
| `docs/06-firmware-contracts.md`, `docs/09-testing.md`, `docs/11-requirements-traceability.md` | Sinkronisasi perilaku, prosedur smoke dan evidence setelah verifikasi. |

File konfigurasi adalah sumber baca. `main.cpp`, Stage 1–3, BOM, GPIO, desain mekanik, OpenGL, smoke 08, diagram utama dan roadmap terkunci tetap di luar perubahan implementasi Stage 4. Jika percobaan gagal, keluarkan hanya perubahan Stage 4 dari patch setelah review diff. Pertahankan perubahan yang sudah ada pada awal stage.

## Acceptance criteria dan TDD

### 1. Baseline dan boundary PWM

- [ ] Dari `code_hardware/`, jalankan `pio test -e native` dan `pio run -e smoke_06_servo_s1 -e smoke_07_servo_s2` sebelum edit. Rekam command, exit code dan output. Bandingkan native dengan 36 tes dari laporan Stage 3. Roadmap mencantumkan verifikasi smoke sebagai prerequisite. Bukti cold boot, gerak dan arus fisik tetap tertunda.
- [ ] Buat shim Servo/Peripheral Manager yang merekam frekuensi, pin, channel, batas attach, urutan pulsa dan detach. Shim membedakan kegagalan yang mengembalikan nilai negatif, `attached()==false`, dan attach yang tampak sukses di library tetapi tidak membuat registry LEDC. Shim menolak penulisan sebelum attach, modelkan pelepasan per-channel, dan izinkan kanal 0.
- [ ] Tulis assertion RED untuk kedua actuator. Command/tick sebelum init tidak menulis, attach channel 0 yang terdaftar sukses, kegagalan attach tidak menulis, dan re-init setelah kegagalan pulih. Tambahkan kasus pin sudah memiliki PWM, hilangnya routing saat aktif, pertahanan terhadap pembaruan setpoint pada fault, dan detach salah satu actuator tanpa mengganggu yang lain. Jalankan `pio test -e native -f native/test_actuators` pada stub terkompilasi untuk mendokumentasikan kegagalan perilaku.
- [ ] Implementasikan `begin()`, `detach()` dan status dasar. GREEN mensyaratkan pin/frekuensi/amplop yang benar, first requested pulse 500 µs S1 dan 1500 µs S2 dengan konfigurasi saat ini, dan tak ada penulisan pada jalur attach gagal. Uji `begin()` ulang saat sehat agar tidak melakukan attach/tulis ulang.

### 2. Mapping, state dan slew

- [ ] Tulis tes RED untuk S1 close→open→close, S2 W1/W2/W3 dan standby, `None` serta enum di luar domain, sudut minimum/maksimum dan tepat di luar batas, input nonfinite, dan inversi masing-masing. Gunakan ekspektasi PWM independen pada endpoint, posisi antara dan lintasan. Test inversi menyuplai kedua nilai flag ke helper tanpa mengubah konfigurasi proyek. Untuk S2, assert envelope efektif 1078–1922 µs dan target 1111/1500/1889 µs dari snapshot ini.
- [ ] Tulis tes RED untuk satu langkah saat interval tepat terpenuhi, tiada tulisan satu ms lebih awal, lintasan dua arah dan langkah akhir S2 yang kurang dari 2°, tick terlambat beberapa interval dengan satu langkah maksimum, rollover `uint32_t`, command sama yang tidak menunda jadwal, `Busy`, dan S1 close yang membalik arah tanpa bypass interval. Uji detach saat idle/moving, tick dan command setelah detach, serta recovery bersih pada init berikutnya.
- [ ] Implementasikan `commandOpen()`, `commandClose()`, `commandBin()`, `commandStandby()`, `tick(uint32_t)`, `currentAngleDeg()`, `isMoving()`, dan `state()` S1 sesuai aturan di atas. GREEN mensyaratkan tidak ada overshoot atau pulsa di luar batas sepanjang gerak. Periksa code path untuk memastikan slew bebas `delay()` dan busy wait.
- [ ] Mutasi sementara pada salinan di direktori sementara. Jalankan minimal tiga mutasi independen **loloskan attach tanpa registry**, **balik tanda mapping S2 atau hilangkan guard sudut**, dan **proses backlog saat tick terlambat**. Simpan command, exit code, nama assertion yang jatuh, serta hasil asli yang tetap GREEN. Pastikan mutasi gagal pada assertion yang ditargetkan, dan konfirmasi source produksi identik sebelum/sesudah percobaan.

### 3. Smoke, review dan handoff

- [ ] Dari kondisi `INPUT` disarmed, hanya `ARM 0` eksplisit boleh memanggil driver `begin()` ke posisi awal. Smoke 06 menjalankan `OPEN`/`CLOSE`, smoke 07 menjalankan `W1`/`W2`/`W3`. Panggil tick dari loop dan laporkan hasil command, setpoint akhir serta error. `DETACH`/`STOP` melepas output dan kembali disarmed. Gagal attach tidak boleh dicetak sebagai success.
- [ ] Pertahankan mode manual `CAL ARM 0` dari kondisi detached dengan `ANG <deg>` pada S1 dan `MECH <deg>` pada S2. Jalur kalibrasi memakai validasi, initial setpoint, mapping, langkah dan batas yang sama. Mode normal dan manual tidak boleh memegang pin bersamaan. Validasi numerik mengonsumsi seluruh argumen. Tolak input invalid tanpa bergerak atau arm. Manual memungkinkan memilih sudut antara target desain untuk bench tanpa horn yang telah disetujui. API produksi tetap.
- [ ] Jalankan fresh regression `pio test -e native` dan build `pio run -e esp32doit-devkit-v1 -e smoke_06_servo_s1 -e smoke_07_servo_s2`. Pastikan 36 tes lama tetap lulus plus tes baru dan setiap smoke menautkan driver produksi. Verifikasi disarm startup serta arm, command dan detach secara statis. Jalankan skenario itu di Wokwi hanya jika fixture servo yang cocok dan akses runtime tersedia. Jika tidak, rekam `NOT RUN`.
- [ ] Pisahkan bukti statis, native, mutation, build, runtime dan bench. Validasi bench yang diusulkan mencakup pulsa awal cold boot/reattach/stop, arah, endpoint, arus, tegangan Rail B berbeban dan gerak halus/settle. Rekam tabel untuk PAS Tahap 4 yang menjelaskan peran SG90/MG996R, torsi, beban dan daya berdasarkan pengukuran. Untuk planning ini semua eksekusi tes `NOT RUN` dan bench `PENDING_PHYSICAL_VALIDATION`.
- [ ] Review diff dan acceptance criteria, update dokumentasi dan tulis laporan bernomor berikutnya. Berhenti pada Stage 4 setelah verifikasi yang diizinkan.

## Risiko dan kesiapan assembly

Prioritas review adalah false success dari attach, pulsa pertama atau sisa duty pada channel yang dipakai ulang, pembalikan mount, lonjakan langkah setelah scheduler terlambat, dan kebocoran mode manual dari startup disarmed. Status perintah hanya membuktikan bahwa setpoint diminta oleh driver. Detach berhenti menggerakkan melalui PWM, dengan posisi gate/chute setelahnya bergantung pada mekanisme dan beban. Klaim torsi, tidak ada benturan, posisi fisik, atau stabilitas rail menunggu bench.

**Usulan untuk persetujuan terpisah.** Setelah Stage 4, selesaikan referensi assembly Wokwi 19/19 jenis barang dan wiring pin-by-pin sebelum perakitan fisik pertama atau dimulainya Stage 5, mana yang lebih dahulu. Sertakan pemetaan fisik→virtual serta tanda simulated/visual agar tim bisa menelusuri jalur aktual. STD-WOKWI-01 hingga STD-WOKWI-04 tetap berlaku. Jadwal terkunci diagram assembly tetap Stage 17 sampai keputusan terpisah. Full-system Wokwi integration tetap Stage 17. [Standar dan status](../../PROJECT_BASELINE.md#9-wokwi-assembly-reference--locked) · [Roadmap dan usulan sebelumnya](../../code_hardware/docs/10-development-roadmap.md#stage-17--full-system-integration-testing-wokwi--bench)

**Verifikasi planning.** Pemeriksaan statis `git diff --check`, tautan relatif artifact, hitungan mapping S2, dan perbandingan digest diff tracked serta file untracked di luar `artifact/` selesai dengan exit 0. Digest sebelum/sesudah identik. Bukti baseline 36 tes berasal dari Stage 3. Native, build, mutation, runtime dan bench Stage 4 tetap tertunda.

**Handoff.** Skill `using-superpowers`, `writing-plans` dan `verification-before-completion` diterapkan manual dari `superpowers-main/skills/`. Checklist ditulis di Markdown dan ditinjau mandiri. Sesi implementasi membaca ulang baseline, dua kontrak actuator, konfigurasi, smoke, versi Servo terpasang dan rencana ini. Langkah berikutnya menunggu `APPROVE STAGE 4`.
