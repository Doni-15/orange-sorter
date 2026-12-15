# Stage 3 — Implementasi renderer SSD1306

12 Desember 2026, 07:43–07:52 WIB. Codex. Doni memberi `APPROVE STAGE 3`. Implementasi dan verifikasi lokal selesai. Stage 3 `PARTIAL` karena Wokwi runtime belum dijalankan. Stage 1 dan Stage 2 tetap `PARTIAL`. [Rencana yang disetujui](001-plan.md)

Baseline `master` di `89e05c1a25a2f7be879b9d2321c39224c37d5be2`. Sebelum perubahan, `pio test -e native` lulus 26/26 dan `pio run -e smoke_05_oled` berhasil, keduanya exit 0. OLED tahap ini hanya dipakai di fixture akademik.

## Implementasi dan kepemilikan

| File | Perubahan |
|---|---|
| `code_hardware/src/hardware/Display.cpp`, `include/hardware/Display.hpp` | Tiga metode publik, status ACK, frame teks dari snapshot const dan semantik error. Public API dan enum tetap. |
| `code_hardware/test/native/support/Wire.h`, `test/native/support/Adafruit_SSD1306.h` | Ekspektasi alamat per transaksi dengan default 0x29 untuk Stage 1. Shim OLED memodelkan opsi init, clock, buffer ke frame, dan batas koordinat teks. |
| `code_hardware/test/native/test_display/test_main.cpp` | Sepuluh tes perilaku untuk init, NACK dan error lain, format, muatan teks, recovery dan baca sensor setelah render. Snapshot record dan counter diuji tetap identik. |
| `code_hardware/platformio.ini`, `test/hardware/smoke_05_oled.cpp` | Filter build memakai driver yang sama. Smoke 05 menampilkan status dan ringkasan sintetis serta memeriksa baca TCS34725 setelah render. |
| `code_hardware/simulation/wokwi/fixtures/smoke_05_oled/{diagram.json,wokwi.toml}` | Fixture akademik terpisah, memakai chip TCS34725 yang sudah ada. Diagram utama/workspace dan BOM tetap. |
| `code_hardware/docs/06-firmware-contracts.md`, `docs/09-testing.md`, `docs/11-requirements-traceability.md` | Kontrak ACK/flush, prosedur smoke dan status bukti. |
| `code_hardware/docs/10-development-roadmap.md`, `artifact/README.md`, laporan ini | Usulan jadwal assembly, update bukti dan handoff. |

- `Pins.hpp` memiliki SDA 21/SCL 22. `HardwareConfig.hpp` memiliki alamat `0x3C`, ukuran 128×64, reset −1 dan clock 100 kHz. Kode status Wire dan metrik font default dimiliki driver secara privat. 21 kolom dan delapan baris diturunkan dari ukuran layar serta sel 6×8 piksel. Smoke 05 memiliki interval demo 2 detik. Baud di `SystemConfig.hpp`.
- Arduino-ESP32 3.3.12 dan Adafruit SSD1306 2.5.18/GFX 2.0.0 tetap terpin. Wire berjalan pada satu task. Driver menginisialisasi Wire dengan pin dan clock resmi, lalu melewatkan `reset=false` dan `periphBegin=false` ke library. Nilai `clkDuring` dan `clkAfter` keduanya 100 kHz. Ini mempertahankan clock proyek lintas init dan render pada bus sesuai baseline.
- Probe init address NACK menghasilkan `DeviceNotFound`. Kegagalan bus, error probe lain atau kegagalan library init menghasilkan `RenderFailed`. Probe sebelum render juga mengembalikan `RenderFailed` saat gagal dan driver meminta `begin()` ulang. Render sebelum init menghasilkan `NotInitialized`. Frame memakai field dari snapshot, termasuk counter 32-bit penuh. Teks status melebihi kapasitas mendapat elipsis. Nilai invalid atau format angka yang tidak muat diberi penanda.
- Source library terpasang melakukan `malloc(WIDTH * ((HEIGHT + 7) / 8))` saat framebuffer belum tersedia. Hasilnya satu alokasi 1.024 byte yang digunakan kembali. Renderer menggunakan buffer teks tetap di stack dan hanya membaca `SortingRecord`, `SortingCountersSnapshot`, serta argumen koneksi. Aturan STD-I2C-01/02, STD-TEST-01 dan STD-WOKWI-01–04 tetap berlaku.

## Verifikasi

Perintah PlatformIO dijalankan dari `code_hardware/` dengan telemetri dan pemeriksaan update dinonaktifkan. Log lokal ada di `/tmp/orange-stage3.6cF2Jb`.

| Pemeriksaan | Command atau bukti | Hasil |
|---|---|---|
| Baseline | `pio test -e native`, `pio run -e smoke_05_oled` | Exit 0. 26/26 dan build smoke lama berhasil. |
| TDD RED / GREEN | `pio test -e native -f native/test_display` | Stub terkompilasi dan sembilan tes gagal pada assertion, satu tes lulus. Setelah implementasi, exit 0 dengan 10/10 lulus. |
| Regresi akhir | `pio test -e native` | Exit 0. **36/36 lulus**, termasuk semua 26 tes lama. |
| Build | `pio run -e esp32doit-devkit-v1 -e smoke_05_oled -e smoke_03_tcs34725` | Exit 0, **3/3**. Map smoke 05 menautkan `Display.cpp.o` dan library SSD1306. Warning build berasal dari ESP32Servo yang telah terpin. |
| Fixture lint | `wokwi-cli lint simulation/wokwi/fixtures/smoke_05_oled` | Exit 0, satu info untuk tipe ESP32 DevKit V1. Jalur ELF, BIN dan WASM diverifikasi secara statis. |
| Wokwi runtime | Pemeriksaan `WOKWI_CLI_TOKEN` | `NOT RUN`. Token belum tersedia. Tampilan visual dan bus virtual runtime tetap menunggu. |
| OLED fisik | Di luar MVP | `NOT RUN`. |
| Integritas | Hash file dilindungi, `git diff --check`, manifest, public API | Exit 0. Driver warna/ukuran, dependency, GPIO, BOM, OpenGL, diagram utama dan jadwal terkunci dipertahankan. |
| Isolasi OLED dari startup MVP | `xtensa-esp32-elf-nm -C --defined-only` pada masing-masing ELF utama dan smoke 05 | Exit 0. Simbol `Display` dan SSD1306 hanya ditemukan pada ELF smoke 05. |

Tiga mutation check memakai `sed` pada stdin `g++ -std=c++17 -Wall -Wextra -Iinclude -Itest/native/support -I.pio/libdeps/native/Unity/src -x c++ - -x none src/hardware/ColorSensor.cpp test/native/test_display/test_main.cpp` dan Unity yang terpasang. Mengaktifkan `periphBegin` membuat tes mendeteksi dua pemanggilan Wire begin (exit 1). Mengubah clock transfer ke 400 kHz gagal pada pemeriksaan clock (exit 1). Melewati probe render menggagalkan enam tes, termasuk tes NACK dan recovery (exit 6). Source produksi tidak dimutasi di disk.

Review independen menemukan bahwa objek OLED global sempat menambah konstruktor startup dan 84 byte BSS pada ELF utama. Setelah objek dipindah ke static lokal yang dibentuk saat driver dipakai, pemeriksaan linker dan simbol mengonfirmasi main tidak memuat objek atau metode library OLED. Semua native test dan ketiga build dijalankan kembali setelah perubahan ini.

## Keterbatasan dan handoff

ACK membuktikan respons alamat saat probe. Source Adafruit SSD1306 2.5.18 mengembalikan `void` dari `display()` dan tidak meneruskan status tiap `endTransmission()`. `Ok` berarti permintaan frame dilakukan setelah probe, dengan keterbatasan bahwa kegagalan setelah probe dapat terjadi tanpa teramati. Native test memeriksa urutan dan muatan, sementara keterbacaan piksel serta koeksistensi runtime menunggu fixture. Pada 100 kHz, muatan 1.024 byte memerlukan sekitar 92 ms sebelum overhead. Pemanggil selanjutnya harus mempertimbangkan durasi ini pada jalur kendali.

[Roadmap](../../code_hardware/docs/10-development-roadmap.md#stage-17--full-system-integration-testing-wokwi--bench) mencatat usulan untuk keputusan terpisah agar diagram assembly 19/19 barang dan wiring pin-by-pin tersedia sebelum perakitan fisik pertama, karena Stage 5 membutuhkan hardware. Jadwal terkunci diagram assembly dan integrasi penuh Wokwi tetap Stage 17.

Langkah berikutnya adalah validasi runtime smoke 05 pada fixture akademik ketika akses Wokwi tersedia. Stage 4 menunggu keputusan Doni. Eksekusi memakai skill lokal `executing-plans`, `test-driven-development` dan `verification-before-completion` secara manual.

## Source lengkap `Display.cpp`

```cpp
#include "hardware/Display.hpp"

#include <Adafruit_SSD1306.h>
#include <Wire.h>

#include <cmath>
#include <cstddef>
#include <cstdio>

#include "config/HardwareConfig.hpp"
#include "config/Pins.hpp"

namespace orange_sorter::hardware {
namespace {

using config::HardwareConfig;
using config::Pins;

// Adafruit GFX's default font at text size 1 occupies 6 × 8 pixels per cell.
constexpr uint8_t kGlyphWidthPx = 6;
constexpr uint8_t kGlyphHeightPx = 8;
constexpr std::size_t kColumns = HardwareConfig::kOledWidthPx / kGlyphWidthPx;
constexpr uint8_t kRows = HardwareConfig::kOledHeightPx / kGlyphHeightPx;
constexpr std::size_t kValueColumns = 8;
constexpr uint8_t kWireOk = 0;
constexpr uint8_t kWireAddressNack = 2;
constexpr const char* kMissing = "--";
static_assert(kColumns >= 21 && kRows >= 8, "SSD1306 summary requires 21 columns and 8 rows");

Adafruit_SSD1306& displayDevice() {
    static Adafruit_SSD1306 screen(HardwareConfig::kOledWidthPx, HardwareConfig::kOledHeightPx, &Wire,
                                  HardwareConfig::kOledResetPin, HardwareConfig::kI2cClockHz,
                                  HardwareConfig::kI2cClockHz);
    return screen;
}

uint8_t probe() {
    Wire.beginTransmission(HardwareConfig::kOledI2cAddress);
    return Wire.endTransmission();
}

void drawLine(uint8_t row, const char* text) {
    auto& screen = displayDevice();
    screen.setCursor(0, row * kGlyphHeightPx);
    screen.print(text);
}

void drawStatusText(uint8_t row, uint8_t endRow, const char* text) {
    if (!text || !*text) {
        drawLine(row, "-");
        return;
    }

    for (; row < endRow && *text; ++row) {
        char line[kColumns + 1]{};
        for (std::size_t col = 0; col < kColumns && *text; ++col, ++text) {
            line[col] = (*text >= ' ' && *text <= '~') ? *text : '?';
        }
        if (row + 1 == endRow && *text) {
            std::snprintf(line + kColumns - 3, 4, "...");
        }
        drawLine(row, line);
    }
}

const char* maturityLabel(models::MaturityCategory category) {
    switch (category) {
        case models::MaturityCategory::Mentah: return "Mentah";
        case models::MaturityCategory::SetengahMatang: return "Set.Mat";
        case models::MaturityCategory::Matang: return "Matang";
        default: return kMissing;
    }
}

const char* sizeLabel(models::SizeCategory category) {
    switch (category) {
        case models::SizeCategory::Kecil: return "Kecil";
        case models::SizeCategory::Sedang: return "Sedang";
        case models::SizeCategory::Besar: return "Besar";
        default: return kMissing;
    }
}

const char* gradeLabel(models::BusinessGrade grade) {
    switch (grade) {
        case models::BusinessGrade::NotApplicable: return "N/A";
        case models::BusinessGrade::Ekonomis: return "Ekonomis";
        case models::BusinessGrade::Standar: return "Standar";
        case models::BusinessGrade::Premium: return "Premium";
        default: return kMissing;
    }
}

const char* formatValue(char (&text)[kValueColumns + 1], const char* format, float value) {
    if (!std::isfinite(value)) {
        return kMissing;
    }
    const int length = std::snprintf(text, sizeof(text), format, static_cast<double>(value));
    return length >= 0 && static_cast<std::size_t>(length) < sizeof(text) ? text : kMissing;
}

}  // namespace

DisplayError Display::begin() {
    initialized_ = false;
    if (!Wire.begin(Pins::kI2cSda, Pins::kI2cScl, HardwareConfig::kI2cClockHz)) {
        return DisplayError::RenderFailed;
    }
    const uint8_t status = probe();
    if (status != kWireOk) {
        return status == kWireAddressNack ? DisplayError::DeviceNotFound : DisplayError::RenderFailed;
    }

    // The caller owns Wire lifecycle, and this board has no reset pin.
    auto& screen = displayDevice();
    if (!screen.begin(SSD1306_SWITCHCAPVCC, HardwareConfig::kOledI2cAddress, false, false)) {
        return DisplayError::RenderFailed;
    }
    screen.clearDisplay();
    screen.setTextSize(1);
    screen.setTextColor(SSD1306_WHITE);
    screen.setTextWrap(false);
    screen.display();
    initialized_ = true;
    return DisplayError::Ok;
}

DisplayError Display::prepareFrame(bool isOnline) {
    if (!initialized_) {
        return DisplayError::NotInitialized;
    }
    if (probe() != kWireOk) {
        initialized_ = false;
        return DisplayError::RenderFailed;
    }
    displayDevice().clearDisplay();
    drawLine(0, isOnline ? "[ONLINE]" : "[OFFLINE]");
    return DisplayError::Ok;
}

DisplayError Display::showStatus(const char* title, const char* detail, bool isOnline) {
    const auto result = prepareFrame(isOnline);
    if (result != DisplayError::Ok) {
        return result;
    }

    drawStatusText(1, 2, title);
    drawStatusText(2, kRows, detail);
    displayDevice().display();
    return DisplayError::Ok;
}

DisplayError Display::showSortingSummary(const models::SortingRecord& record,
                                         const SortingCountersSnapshot& counters, bool isOnline) {
    const auto result = prepareFrame(isOnline);
    if (result != DisplayError::Ok) {
        return result;
    }

    char line[kColumns + 1];
    const auto& color = record.measurement.color;
    if (color.valid) {
        std::snprintf(line, sizeof(line), "RGB %u/%u/%u", static_cast<unsigned>(color.red),
                      static_cast<unsigned>(color.green), static_cast<unsigned>(color.blue));
        drawLine(1, line);
    } else {
        drawLine(1, "RGB --");
    }

    char value[kValueColumns + 1];
    const auto& size = record.measurement.size;
    const auto& classification = record.classification;
    const char* diameter = size.valid
        ? formatValue(value, "%.2f cm", size.estimatedDiameterMm / 10.0f) : kMissing;
    const char* grade = classification.valid ? gradeLabel(classification.businessGrade) : kMissing;
    std::snprintf(line, sizeof(line), "D:%s G:%s", diameter, grade);
    drawLine(2, line);

    const char* maturity = classification.valid ? maturityLabel(classification.maturity) : kMissing;
    const char* category = classification.valid ? sizeLabel(classification.size) : kMissing;
    std::snprintf(line, sizeof(line), "C:%s U:%s", maturity, category);
    drawLine(3, line);

    const char* angle = formatValue(value, "%+.1fdeg", record.servoS2AngleDeg);
    std::snprintf(line, sizeof(line), "S1:%s S2:%s", record.gateReleased ? "lepas" : "belum", angle);
    drawLine(4, line);

    // Two uint32_t counters can take all 21 columns, including the separator.
    drawLine(5, "W1 W2 / W3 INVALID");
    std::snprintf(line, sizeof(line), "%lu %lu", static_cast<unsigned long>(counters.mentahCount),
                  static_cast<unsigned long>(counters.setengahMatangCount));
    drawLine(6, line);
    std::snprintf(line, sizeof(line), "%lu %lu", static_cast<unsigned long>(counters.matangCount),
                  static_cast<unsigned long>(counters.invalidCount));
    drawLine(7, line);

    displayDevice().display();
    return DisplayError::Ok;
}

}  // namespace orange_sorter::hardware
```
