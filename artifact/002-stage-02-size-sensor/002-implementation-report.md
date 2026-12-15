# Stage 2 — Implementasi dan verifikasi driver HC-SR04

12 Desember 2026, 07:28 WIB. Codex. Doni memberi `APPROVE STAGE 2`. Implementasi lokal dan verifikasi otomatis selesai. Status keseluruhan `PARTIAL`, menunggu Wokwi runtime dan validasi fisik. [Rencana yang disetujui](001-plan.md)

Baseline `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`. Working tree sudah memuat perubahan Stage 1. Baseline baru dari `code_hardware/` lulus 16/16 pada `pio test -e native` dan build `pio run -e smoke_04_hcsr04` berhasil, keduanya exit 0.

## Perubahan

| File | Perubahan |
|---|---|
| `code_hardware/src/hardware/SizeSensor.cpp` | GPIO init dan satu pulse ECHO terukur, konversi ke mm, serta penanganan error |
| `code_hardware/include/hardware/SizeSensor.hpp` | Komentar tentang output pada error, sifat sinkron dan kepemilikan interval. Tanda tangan API dan enum tetap. |
| `code_hardware/test/native/support/Arduino.h` | Shim mencatat mode, level, pin, urutan, waktu virtual dan timeout. Tiga fase ECHO berbagi satu anggaran. Injeksi durasi mustahil dibatasi ke tes guard defensif. |
| `code_hardware/test/native/test_size_sensor/test_main.cpp` | Sepuluh tes baru untuk perilaku driver. Enam belas tes sebelumnya tetap ada dan lulus. |
| `code_hardware/platformio.ini`, `test/hardware/smoke_04_hcsr04.cpp` | Target native dan smoke 04 memakai driver yang sama. Smoke 04 mencetak mm valid atau kode error. |
| `code_hardware/docs/06-firmware-contracts.md`, `docs/09-testing.md` | Kontrak raw, anggaran blocking, tanggung jawab interval dan prosedur pembuktian smoke |
| `artifact/README.md`, laporan ini | Persetujuan, hasil dan handoff |

Stage 2 hanya mengimplementasikan `begin()` dan `readDistanceMm(float&)`. Setiap error mengosongkan output ke `0.0f`. Setelah inisialisasi, TRIG tetap idle LOW pada akhir pembacaan dan driver dapat dicoba ulang sesudah error. `readSize()` tetap deklarasi Stage 5. Hash menunjukkan driver warna dan file lain yang dilindungi tetap identik. GPIO, BOM 19 barang, konfigurasi aktif, dependensi, model data dan OpenGL dipertahankan.

Eksekusi manual mengikuti `using-superpowers`, `executing-plans`, `test-driven-development`, dan `verification-before-completion`. Checkout aktif memuat perubahan Stage 1 yang diterima, sehingga checklist persisten digunakan langsung di artifact. HEAD dan index Git tetap.

## Konstanta dan timing

| Nilai | Pemilik definisi |
|---|---|
| TRIG GPIO 5, ECHO GPIO 18 | `Pins.hpp` |
| HIGH 10 µs, timeout 30.000 µs, kecepatan suara nominal 0,343 mm/µs, dead zone 20 mm | `HardwareConfig.hpp` |
| LOW 2 µs | `kTriggerLowUs` privat di `SizeSensor.cpp`, mempertahankan timing smoke 04 lama |
| Jarak = durasi × kecepatan / 2 | `SizeSensor.cpp`. Pembagian dua merepresentasikan perjalanan bolak-balik. |
| Ceiling durasi | Guard memakai nilai timeout yang sama. Tepat 30.000 µs terlapor berarti 5.145 mm nominal, sebagai batas matematis. Lebih dari timeout menjadi `OutOfRange`. Echo yang belum selesai saat polling melewati deadline menghasilkan `EchoTimeout`. |
| 500 ms, baud 115200 | Interval demo dimiliki smoke 04, baud dimiliki `SystemConfig.hpp`. |

`pulseIn()` pada Arduino-ESP32 3.3.12 memakai satu deadline lintas fase tunggu. Budget nominal per panggilan adalah 30,012 ms, dengan tambahan overhead dan jitter. Pemanggil menjadwalkan interval dari awal ke awal tanpa tumpang tindih, termasuk saat gagal. Untuk pemanggil berikutnya, batas minimum interval harus dikonfirmasi untuk sensor dan ruang ukur aktual. Smoke 04 memakai 500 ms. Driver tidak mengulang ping di dalam satu panggilan.

## Verifikasi

Perintah PlatformIO dijalankan dari `code_hardware/` dengan `PLATFORMIO_SETTING_ENABLE_TELEMETRY=no` dan `PLATFORMIO_SETTING_CHECK_PLATFORMIO_INTERVAL=0`. Log lokal proses tersimpan di `/tmp/orange-stage2-implementation.yqiEb9`.

| Pemeriksaan | Command aktual | Hasil |
|---|---|---|
| Baseline | `pio test -e native` dan `pio run -e smoke_04_hcsr04` | Exit 0. 16/16 native dan build smoke lama berhasil. |
| TDD RED | `pio test -e native -f native/test_size_sensor` | Exit 1 setelah kompilasi. Sepuluh assertion gagal pada stub, termasuk output lama 90 mm yang belum dikosongkan. |
| TDD GREEN | `pio test -e native -f native/test_size_sensor` | Exit 0, 10/10 |
| Regresi native | `pio test -e native` | Exit 0, **26/26**. 10 tes HC-SR04, 12 tes TCS34725 dan 4 tes kontrak. |
| Build firmware dan smoke | `pio run -e esp32doit-devkit-v1 -e smoke_04_hcsr04 -e smoke_03_tcs34725` | Exit 0, **3/3**. `SizeSensor.cpp` dikompilasi untuk firmware dan smoke 04. Map smoke 04 mengaitkan referensi `pulseIn` driver dengan `wiring_pulse.c.o`. Warning berasal dari variabel tak terpakai pada dependensi ESP32Servo yang tetap terpin. |
| Scope | `git diff --check`, checksum dan perbandingan manifest/API | Exit 0. Filter Stage 2 bertambah pada native dan smoke 04, serta versi dan filter lain cocok dengan baseline. |
| Wokwi runtime | Wokwi CLI 0.29.1 tersedia, `WOKWI_CLI_TOKEN` tidak tersedia | `NOT RUN`. |
| Cold boot, echo fisik, jarak referensi dan flashing | Bench | `PENDING_PHYSICAL_VALIDATION`. |

Kasus native meliputi GPIO dan trigger, ECHO tertahan LOW atau HIGH, pulsa yang naik tanpa turun, deadline gabungan, 1.000 µs → 171,5 mm, 116/117 µs di sekitar dead zone, 30.000 µs inklusif, injeksi 30.001 µs, dan sukses → timeout → sukses tanpa init ulang. Shim menjalankan tiga fase virtual dan mencatat transaksi. Akurasi akustik, jitter pada target, GPIO 5 cold boot dan kondisi divider tetap membutuhkan bench.

### Mutation verification

Setiap varian dikompilasi lewat stdin ke executable sementara. Tidak ada perubahan pada source repo dalam langkah ini. Bentuk command yang dijalankan dari `code_hardware/` adalah sebagai berikut.

```bash
stage2_run=/tmp/orange-stage2-implementation.yqiEb9
unity_dir=.pio/libdeps/native/Unity/src
gcc -I"$unity_dir" -c "$unity_dir/unity.c" -o "$stage2_run/unity.o"
sed "$edit" src/hardware/SizeSensor.cpp |
    g++ -std=c++17 -Wall -Wextra -Iinclude -Itest/native/support -I"$unity_dir" \
        -x c++ - -x none test/native/test_size_sensor/test_main.cpp \
        "$stage2_run/unity.o" -o "$stage2_run/$label"
"$stage2_run/$label"
```

| Varian | Nilai `edit` | Hasil |
|---|---|---|
| `missing-trigger-low` | `/delayMicroseconds(HardwareConfig::kHcSr04TriggerPulseUs);/{n;d;}` | Exit 8. Delapan tes gagal. Tes urutan menerima 3 panggilan dengan ekspektasi 4. |
| `extended-timeout` | `s/pulseIn(Pins::kUltrasonicEcho, HIGH, HardwareConfig::kHcSr04EchoTimeoutUs)/pulseIn(Pins::kUltrasonicEcho, HIGH, 1000000ul)/` | Exit 6. Enam tes gagal. Tes argumen membaca 1.000.000 µs dan tes deadline gabungan mendeteksi `Ok` yang keliru. |
| `missing-round-trip-factor` | `s@kSpeedOfSoundMmPerUs / 2.0f@kSpeedOfSoundMmPerUs@` | Exit 4. Empat tes gagal. Echo referensi menghasilkan 343 mm dari 1.000 µs, dengan ekspektasi 171,5 mm. |

Review independen read-only tidak menemukan blocker pada driver, integrasi smoke atau pengujian lokal. Batas inklusif 30.000 µs adalah tes atas durasi yang dikembalikan shim. Pengukuran deadline di core fisik tetap menunggu bench. Catatan minor ditunda sesuai cakupan dokumentasi rencana. [Baris Tahap 3 pada matriks keterlacakan](../../code_hardware/docs/11-requirements-traceability.md#L18) masih mencatat status lama driver inti.

## Handoff

Lanjutkan validasi smoke 04 pada runtime Wokwi setelah akses tersedia. Gunakan build smoke 04, [rencana verifikasi](001-plan.md) dan [wiring baseline](../../PROJECT_BASELINE.md#3-wiring-dan-gpio). Bench dan flashing membutuhkan persetujuan terpisah. Stage 3 menunggu keputusan Doni.

## Source lengkap `SizeSensor.cpp`

```cpp
#include "hardware/SizeSensor.hpp"

#include <Arduino.h>

#include "config/HardwareConfig.hpp"
#include "config/Pins.hpp"

namespace orange_sorter::hardware {
namespace {

using config::HardwareConfig;
using config::Pins;
constexpr uint32_t kTriggerLowUs = 2u;

}  // namespace

SizeSensorError SizeSensor::begin() {
    pinMode(Pins::kUltrasonicTrig, OUTPUT);
    digitalWrite(Pins::kUltrasonicTrig, LOW);
    pinMode(Pins::kUltrasonicEcho, INPUT);
    initialized_ = true;
    return SizeSensorError::Ok;
}

SizeSensorError SizeSensor::readDistanceMm(float& outDistanceMm) {
    outDistanceMm = 0.0f;
    if (!initialized_) {
        return SizeSensorError::NotInitialized;
    }

    digitalWrite(Pins::kUltrasonicTrig, LOW);
    delayMicroseconds(kTriggerLowUs);
    digitalWrite(Pins::kUltrasonicTrig, HIGH);
    delayMicroseconds(HardwareConfig::kHcSr04TriggerPulseUs);
    digitalWrite(Pins::kUltrasonicTrig, LOW);

    const unsigned long echoUs =
        pulseIn(Pins::kUltrasonicEcho, HIGH, HardwareConfig::kHcSr04EchoTimeoutUs);
    if (echoUs == 0ul) {
        return SizeSensorError::EchoTimeout;
    }
    if (echoUs > HardwareConfig::kHcSr04EchoTimeoutUs) {
        return SizeSensorError::OutOfRange;
    }

    // ECHO measures the round trip from the transducer to the target and back.
    const float distanceMm = static_cast<float>(echoUs) * HardwareConfig::kSpeedOfSoundMmPerUs / 2.0f;
    if (distanceMm < HardwareConfig::kHcSr04DeadZoneMm) {
        return SizeSensorError::BelowDeadZone;
    }

    outDistanceMm = distanceMm;
    return SizeSensorError::Ok;
}

}  // namespace orange_sorter::hardware
```
