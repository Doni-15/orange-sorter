# Stage 1 — Remediasi pengujian terarah

12 Desember 2026, 00:14–00:16 WIB. Codex. Doni memberi `APPROVE STAGE 1 TEST REMEDIATION` setelah menerima [focused review](004-focused-quality-review.md). Remediasi `VERIFIED`. Stage 1 `PARTIAL` karena runtime Wokwi dan validasi fisik masih tertunda.

Baseline `master` pada `89e05c1a25a2f7be879b9d2321c39224c37d5be2`. Working tree sudah memuat perubahan Stage 1 yang tercatat di [laporan implementasi](003-implementation-report.md).

## Perubahan

- [x] [Shim Wire](../../code_hardware/test/native/support/Wire.h#L37) membedakan idle, tulis, dan repeated start siap. `endTransmission(false)` menyiapkan combined read. `requestFrom()` menolak urutan yang tidak sesuai dengan kontrak Stage 1 dan membersihkan buffer RX milik shim. Penyuntikan jumlah RX terlapor terpisah dari byte yang dapat dibaca hanya aktif pada skenario yang memintanya.
- [x] [Suite driver](../../code_hardware/test/native/test_color_sensor/test_main.cpp) mencakup tulis ENABLE terakhir dengan error Wire 5 dan `Wire.read() == -1` pada byte Blue terakhir setelah laporan dua byte. Tes memeriksa `ReadFailed`, status belum siap, `NotInitialized` pada baca berikutnya, hasil kosong, serta recovery setelah `begin()` berhasil.
- [x] [PROJECT_BASELINE.md](../../PROJECT_BASELINE.md) mencatat `STD-TEST-01` di §1 serta `STD-I2C-01` dan `STD-I2C-02` di §3. BOM 19 barang dan parameter hardware cocok persis dengan snapshot awal.
- [x] `artifact/README.md` menunjuk hasil remediasi. Laporan audit dan implementasi sebelumnya tetap tersedia.

Skill lokal `using-superpowers`, `test-driven-development` dan `verification-before-completion` diterapkan manual. Referensi perilaku shim adalah source Wire Arduino-ESP32 3.3.12 yang diperiksa pada review. Model terbatas pada kontrak master yang dipakai driver Stage 1.

## Bukti mutation

Perintah dijalankan dari `code_hardware/`. Sebelum perubahan shim, direktori bukti dibuat dengan `mktemp -d /tmp/orange-stage1-remediation.XXXXXX`. Hasil lokal berada di `/tmp/orange-stage1-remediation.HaRRyl`. Transformasi hanya melewati stdin compiler. File produksi dapat diperiksa ulang terhadap hash awal.

```bash
stage1_remediation=/tmp/orange-stage1-remediation.HaRRyl
unity_dir=.pio/libdeps/native/Unity/src
gcc -I"$unity_dir" -c "$unity_dir/unity.c" -o "$stage1_remediation/unity.o"

# Kompilasi kontrol setelah shim diperbaiki, dengan 10 tes driver yang sama.
g++ -std=c++17 -Wall -Wextra -Iinclude -Itest/native/support -I"$unity_dir" \
    src/hardware/ColorSensor.cpp test/native/test_color_sensor/test_main.cpp \
    "$stage1_remediation/unity.o" -o "$stage1_remediation/original-fixed-shim"
"$stage1_remediation/original-fixed-shim"

# Kompilasi varian. Jalankan sebelum dan sesudah perubahan shim.
sed 's/Wire.endTransmission(false) != kWireOk || Wire.requestFrom/Wire.requestFrom/' src/hardware/ColorSensor.cpp |
    g++ -std=c++17 -Wall -Wextra -Iinclude -Itest/native/support -I"$unity_dir" \
        -x c++ - -x none test/native/test_color_sensor/test_main.cpp \
        "$stage1_remediation/unity.o" -o "$stage1_remediation/mutation-final"
"$stage1_remediation/mutation-final"
```

Output executable sebelum perubahan bernama `mutation-old`, lalu `mutation-fixed` sebelum dua tes tambahan dan `mutation-final` sesudahnya. Dua varian tambahan memakai perintah kompilasi yang sama dengan substitusi `sed` masing-masing `s/!writeRegister(kRegEnable, kPowerOn | kAdcEnable)/(writeRegister(kRegEnable, kPowerOn | kAdcEnable), false)/` dan `s/if (byte < 0)/if (false)/`.

| Driver | Shim dan suite | Hasil teramati |
|---|---|---|
| Varian melewati repeated start | Lama, 10 tes | Exit 0, 10 lulus, 0 gagal. False positive terulang. |
| Asli | Diperbaiki, 10 tes yang sama | Exit 0, 10 lulus, 0 gagal |
| Varian melewati repeated start | Diperbaiki, 10 tes yang sama | Exit 9, 1 lulus, 9 gagal. Init nominal menerima `ReadFailed` karena combined read ID ditolak. |
| Varian melewati repeated start | Diperbaiki, suite akhir 12 tes driver | Exit 11, 1 lulus, 11 gagal |
| Varian mengabaikan kegagalan tulis ENABLE terakhir | Suite akhir | Exit 1. Tes ENABLE baru gagal dengan `Expected 3 Was 0`. |
| Varian mengabaikan nilai negatif dari `Wire.read()` | Suite akhir | Exit 1. Tes RX baru gagal dengan `Expected 3 Was 0`. |

## Verifikasi akhir dan kepatuhan

Perintah PlatformIO dijalankan dengan `PLATFORMIO_SETTING_ENABLE_TELEMETRY=no` dan `PLATFORMIO_SETTING_CHECK_PLATFORMIO_INTERVAL=0`.

| Pemeriksaan | Perintah atau sumber bukti | Hasil |
|---|---|---|
| Seluruh native test | `pio test -e native` | **PASS**, 16/16. Dua belas tes driver dan empat tes kontrak. Exit 0. |
| Firmware ESP32 dan smoke | `pio run -e esp32doit-devkit-v1 -e smoke_02_i2c_scan -e smoke_03_tcs34725` | **PASS** untuk masing-masing dari tiga target. Exit 0 pada build incremental. |
| Integritas source dan baseline | `sha256sum -c --quiet "$stage1_remediation/protected.sha256"`, `git diff --check` dan `git diff --cached --exit-code` | Exit 0. Hash `ColorSensor.cpp` sebelum/sesudah `e99e4709c73999be371ceb673d3a3737199f1deafa14c6577c005c3bed1dbc71`. Hash source dan header firmware, manifest, fixture, dan OpenGL cocok. HEAD dan index Git tetap. |
| Runtime Wokwi | Pemeriksaan keberadaan `WOKWI_CLI_TOKEN` | `NOT RUN`. Token belum tersedia. |
| Bench | Validasi fisik dan flashing | `PENDING_PHYSICAL_VALIDATION`. |

Risiko terbuka mencakup koeksistensi runtime dan bench, serta penegakan pemilik bus dan inisialisasi pertama pada integrasi. Standar baru mengikat desain integrasi. Batasan empat word yang dapat melintasi konversi tetap berlaku. Langkah berikutnya adalah validasi runtime smoke 03 Stage 1 ketika akses Wokwi tersedia. Baca prosedur `code_hardware/docs/05-wokwi.md` dan standar I²C di baseline sebelum integrasi. Stage 2 menunggu keputusan tersendiri.
