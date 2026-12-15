# Build Configuration & Binary Provenance (`018` — Revision `18r3`)

- **Waktu Pengarsipan:** `2026-12-14T14:53:00+07:00` (WIB)
- **Repository / Baseline:** `Doni-15/orange-sorter` · Branch `master` · HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`
- **Source Manifest:** [`../evidence/18r3-source.sha256`](../evidence/18r3-source.sha256) (**164/164 MATCH** terhadap [`../source/`](../source/))

---

## 1. Locked Toolchain & Dependency Versions

Sumber kebenaran tunggal: [`../source/code_hardware/platformio.ini`](../source/code_hardware/platformio.ini) (diverifikasi pada [`../evidence/18r3-build.txt`](../evidence/18r3-build.txt)):

| Komponen | Versi Terkunci |
|---|---|
| PlatformIO Platform | `espressif32@8.0.0` (Board: `esp32doit-devkit-v1`, 240 MHz, 320 KB RAM, 4 MB Flash) |
| Framework | `framework-arduinoespressif32 @ 4.30312.261116 (3.3.12)` + `esp32-libs @ 3.3.12` |
| Compiler Toolchain | `toolchain-xtensa-esp-elf @ 14.2.0+20260121` |
| Image Tool | `tool-esptool @ 2.50400.0 (5.4.0)` |
| `adafruit/Adafruit TCS34725` | `1.4.4` |
| `adafruit/Adafruit BusIO` | `1.17.4` |
| `adafruit/Adafruit SSD1306` | `2.5.18` |
| `adafruit/Adafruit GFX Library` | `2.0.0` |
| `madhephaestus/ESP32Servo` | `6.0.0` |
| `blynkkk/Blynk` | `1.4.0` |

---

## 2. Archived Firmware Binaries & SHA-256 Checksums

> [!IMPORTANT]
> Seluruh biner berikut adalah **baseline builds tanpa `Secrets.hpp`** (kredensial WiFi/Blynk belum ditanamkan; mode offline-first fail-closed) dan dengan **kalibrasi `Provisional` / model RF `ModelNotReady` / boot `DISARMED`**. Konfigurasi WiFi/Blynk aktual, kalibrasi fisik `Stage 5B`, dan model RF `Stage 8B` memerlukan rebuild dari source.

| Environment | File Biner | RAM Used (327,680 B) | Flash Used (1,310,720 B) | SHA-256 |
|---|---|---:|---:|---|
| `esp32doit-devkit-v1` *(Production, `DISARMED`, `0/7` diag leak)* | [`esp32doit-devkit-v1/firmware.elf`](esp32doit-devkit-v1/firmware.elf) (15,319,044 B) | 23.7% (`77,772 B`) | 87.2% (`1,142,425 B`) | `7963357e5e89272e0e1ff4f15f730e78727d754c830531c0b09f567b1a243903` |
| `esp32doit-devkit-v1` | [`esp32doit-devkit-v1/firmware.bin`](esp32doit-devkit-v1/firmware.bin) (1,158,304 B) | 23.7% (`77,772 B`) | 87.2% (`1,142,425 B`) | `8dcd12f6ddeb28b9440af389f775599a62437c968a98cfa98427e3bf37fc1614` |
| `hardware_diagnostics` *(`STD-DIAG-01`)* | [`hardware_diagnostics/firmware.elf`](hardware_diagnostics/firmware.elf) (15,457,932 B) | 25.1% (`82,292 B`) | 87.0% (`1,140,785 B`) | `f571757eda31b64b25828f908a05e8f627c7b33fe4334ef499bedda72499007c` |
| `hardware_diagnostics` | [`hardware_diagnostics/firmware.bin`](hardware_diagnostics/firmware.bin) (1,156,832 B) | 25.1% (`82,292 B`) | 87.0% (`1,140,785 B`) | `2557af61324c3671e8ecde755dc5448b44cdf4dcbe2afd214460a8e1a8551b3d` |
| `timing_14_blynk` *(WiFi/NTP/Blynk Timing)* | [`timing_14_blynk/firmware.elf`](timing_14_blynk/firmware.elf) (12,958,516 B) | 16.7% (`54,580 B`) | 77.3% (`1,012,573 B`) | `062b04bf94b665e1a0f7f5b574f68ccd7cf6763e022c60bf994a46c58b5190f8` |
| `timing_14_blynk` | [`timing_14_blynk/firmware.bin`](timing_14_blynk/firmware.bin) (1,022,832 B) | 16.7% (`54,580 B`) | 77.3% (`1,012,573 B`) | `78376bfa5f370e5ee333e2bc228678eeef028b8f18cc8bd8997c192dc65017d5` |
| `timing_10a` *(Option A Acquisition Timing)* | [`timing_10a/firmware.elf`](timing_10a/firmware.elf) (6,377,396 B) | 15.8% (`51,692 B`) | 23.3% (`305,592 B`) | `533775b1005bb2eb792f80c85164785d07cfe5492ecd6d6aec3de2ac41c08e79` |
| `timing_10a` | [`timing_10a/firmware.bin`](timing_10a/firmware.bin) (311,056 B) | 15.8% (`51,692 B`) | 23.3% (`305,592 B`) | `60bc5af41d45d97e92291417f7d2c684b19de19665c560cb39386be64cc58988` |

---

## 3. Reproduksi Build Standalone dari Snapshot Ini

Snapshot [`../source/code_hardware/`](../source/code_hardware/) lengkap dan dapat dibangun ulang tanpa bergantung pada direktori scratch atau sesi AGY:

```bash
# Verifikasi checksum source snapshot (164/164)
(cd artifact/018-hardware-diagnostics-and-integration-prep/final/source && \
  sha256sum -c ../evidence/18r3-source.sha256)

# Reproduksi build target ESP32 dari snapshot source
pio run -d artifact/018-hardware-diagnostics-and-integration-prep/final/source/code_hardware -e esp32doit-devkit-v1
pio run -d artifact/018-hardware-diagnostics-and-integration-prep/final/source/code_hardware -e hardware_diagnostics
pio run -d artifact/018-hardware-diagnostics-and-integration-prep/final/source/code_hardware -e timing_14_blynk
pio run -d artifact/018-hardware-diagnostics-and-integration-prep/final/source/code_hardware -e timing_10a
```
