# 05 — Wokwi Assembly Reference dan custom chip TCS34725

## 1. Proyek utama dan fixture

| Jalur | Kegunaan |
|---|---|
| [diagram.json](../diagram.json) dan [wokwi.toml](../wokwi.toml) | Referensi assembly MVP, area A–E. Target firmware tunggal `esp32doit-devkit-v1`, dengan custom TCS34725 yang sudah ada. |
| [Wiring pin-by-pin](04-wiring.md) dan [SVG perakitan fisik](figures/wiring-physical.svg) | Langkah fisik tanpa solder sesuai soket P/G dan posisi breadboard. SVG memperlihatkan bentuk komponen dan tag kabel. [Pratinjau statis tata letak Wokwi](../../artifact/005-wokwi-assembly-reference/evidence/wokwi-closeout.png) |
| [Fixture historis smoke 02](../simulation/wokwi/fixtures/smoke_02_i2c_legacy/diagram.json) | Diagram Phase 0 yang dipertahankan untuk scan I²C lama. Komponen dan wiring legacy hanya berlaku pada fixture ini. |
| [Fixture akademik smoke 05](../simulation/wokwi/fixtures/smoke_05_oled/diagram.json) | Fixture independen untuk renderer OLED dan koeksistensi I²C. Display fisik tetap ditunda dari BOM MVP, dan kewajiban PAS tetap tercatat. |

### Pemetaan 19/19 barang

**Virtual** berarti part/net Wokwi dipasang pada diagram listrik. **Fisik** berarti label atau representasi dari hardware nyata di diagram. Sambungan yang ditandai fisik dirinci di panduan wiring.

| No. | Barang pengadaan | Representasi di diagram dan cakupan |
|---:|---|---|
| 1 | ESP32 DOIT DevKit V1 30-pin | `esp` (**virtual**), `wokwi-esp32-devkit-v1`. Label area C. |
| 2 | TCS34725 | `tcs` (**virtual**), custom chip yang sudah ada. `tcs_label` mencatat `INT` kosong. |
| 3 | HC-SR04 | `hc` (**virtual**), trigger, ECHO dan jarak model. |
| 4 | SG90 | `s1` (**virtual**), servo generik, label SG90 S1 dan pinout konektor. |
| 5 | MG996R | `s2` (**virtual**), servo generik, label MG996R S2 dan pinout konektor. |
| 6 | Horn aluminium 25T | `mg_label` (**fisik**), label horn S2. Horn pada ikon servo generik mewakili perintah sudut. |
| 7 | Breadboard 400/830 titik | `bb` (**virtual**), contoh 400 titik. Label lubang pembagi dan dua strip suplai HC. |
| 8 | Jumper MM/MF/FF | Segmen berwarna (**virtual**) dan `wire_legend` (**fisik**) untuk tipe jumper serta fungsi. |
| 9 | Charger Infinix 45 W, nominal 5 V / 3 A | `usb_c` (**fisik**), dari charger ke kabel USB-C dan terminal. Daya disederhanakan ke titik `rail_b`. |
| 10 | USB-C female screw terminal | `usb_c` (**fisik**), `VBUS/+` ke P1 dan `GND/−` ke G1. |
| 11 | Dua terminal common bus 8 titik | `rail_b:VCC` dan `star:GND` sebagai fan-out (**virtual**). `posblock`/`gndblock` memetakan soket P1–P8 dan G1–G8 (**fisik**). |
| 12 | Resistor 1,2 kΩ × 2 | `r1` terpasang di 4b–10b dan `spare_1k2` tanpa sambungan (**virtual**). |
| 13 | Resistor 2 kΩ × 2 | `r2` terpasang di 10d–16d dan `spare_2k` tanpa sambungan (**virtual**). |
| 14 | Elektrolit 1000 µF / 16 V | C1 pada `caps` (**fisik**), P5 positif, G6 negatif. |
| 15 | Keramik 100 nF × 2 | C2 dan C3 pada `caps` (**fisik**), P6/G7 dan 21f/23f. |
| 16 | Kabel daya merah AWG 18–20 | `usb_c`, `wire_legend` dan trayek merah Rail B (**fisik/virtual**). |
| 17 | Kabel daya hitam AWG 18–20 | `usb_c`, `wire_legend` dan trayek return hitam (**fisik/virtual**). |
| 18 | Dua konektor servo berkabel | `sg90_label` dan `mg_label` (**fisik**), pin `GND/V+/SIG` dan tujuan. Net virtual menghubungkan langsung ke pin servo. |
| 19 | Kabel USB data ESP32 | `usb_data` (**fisik**) dari USB laptop ke ESP32. Dua tautan Serial Monitor tersembunyi (**virtual**) mewakili konsol. |

Bagian fisik yang diwakili teks sengaja tidak menciptakan pin simulator atau jalur virtual tambahan. Ini mencakup charger, USB-C, slot individual terminal, kapasitor, konektor, horn 25T, serta kabel USB data. Jalur P/G ke servo terlihat tanpa melewati breadboard. [Format diagram](https://docs.wokwi.com/diagram-format) · [Anotasi teks Wokwi](https://docs.wokwi.com/parts/wokwi-text) · [STD-WOKWI-01–04](../../PROJECT_BASELINE.md#9-wokwi-assembly-reference--locked)

## 2. Build, lint dan runtime

Dari `code_hardware/`, jalankan:

```sh
pio run -e esp32doit-devkit-v1
wokwi-cli lint --offline .
python scripts/check_wokwi_assembly.py
```

Jalankan `Wokwi: Start Simulator` di VS Code atau `wokwi-cli .` bila akses yang sesuai tersedia. Target utama saat ini menjalankan boot produksi dan mencetak status. Pengujian aktivitas sensor/servo dilakukan di fixture dan tahap integrasi yang sesuai. Verifikasi end-to-end tetap Stage 17. [Konfigurasi resmi Wokwi](https://docs.wokwi.com/vscode/project-config) · [Roadmap](10-development-roadmap.md#wokwi-assembly-reference--after-stage-4)

Untuk menjalankan fixture terpisah, build `smoke_02_i2c_scan` atau `smoke_05_oled`, lalu gunakan salah satu direktori proyek berikut. Runtime CLI memerlukan token yang valid.

```sh
wokwi-cli simulation/wokwi/fixtures/smoke_02_i2c_legacy
wokwi-cli simulation/wokwi/fixtures/smoke_05_oled
```

## 3. Custom TCS34725 Wokwi Chip Specification

Source & binary location: `simulation/wokwi/chips/`
- `tcs34725.chip.c` — Register-level C implementation (by Doni Rivaldo Simamora)
- `tcs34725.chip.json` — Pinout & UI slider controls
- `tcs34725.chip.wasm` — Pre-compiled verified WebAssembly binary (preserved bit-for-bit via SHA-256)
- `wokwi-api.h` — Wokwi Custom Chip C API header

### Interactive Controls (`tcs34725.chip.json`)
| Control ID | Label | Range | Step | Behavior |
|---|---|---|---:|---|
| `red` | Red (R) | `0 .. 65535` | `1` | Simulated Red channel input |
| `green` | Green (G) | `0 .. 65535` | `1` | Simulated Green channel input |
| `blue` | Blue (B) | `0 .. 65535` | `1` | Simulated Blue channel input |
| `clear` | Clear (C) | `0 .. 65535` | `1` | Simulated Clear channel input |
| `scaleByExposure` | Exposure scaling (`0=direct, 1=realistic`) | `0 .. 1` | `1` | `0`: direct ADC-limited count; `1`: linearly scales counts relative to `50.4 ms / 4x` reference exposure (`ATIME` & `AGAIN`) |

### Supported Datasheet Registers (`I²C Address = 0x29`)
| Register | Addr | Access | Supported Behavior |
|---|---|---|---|
| `ENABLE` | `0x00` | R/W | `PON` (`0x01`), `AEN` (`0x02`), `WEN` (`0x08`), `AIEN` (`0x10`); 2.4 ms power-on warmup timer |
| `ATIME` | `0x01` | R/W | Integration cycles `256 - ATIME` (`2.4 ms` step); enforces max ADC count ceiling `cycles × 1024` capped at `65535` |
| `WTIME` | `0x03` | R/W | Wait timer (`2.4 ms` step, `×12` when `WLONG` set) |
| `AILTL..AIHTH` | `0x04..0x07` | R/W | Clear-channel interrupt low/high thresholds |
| `PERS` | `0x0C` | R/W | Interrupt persistence cycle filter |
| `CONFIG` | `0x0D` | R/W | `WLONG` (`0x02`) bit |
| `CONTROL` | `0x0F` | R/W | Analog gain (`0=1x, 1=4x, 2=16x, 3=60x`) |
| `ID` | `0x12` | RO | Fixed device ID **`0x44`** (TCS34725) |
| `STATUS` | `0x13` | RO | `AVALID` (`0x01`) after integration completes; `AINT` (`0x10`) interrupt latch (cleared by special command `0xE6`) |
| `CDATAL..BDATAH` | `0x14..0x1B` | RO | Coherent little-endian 16-bit RGBC block snapshot; supports both auto-increment (`0xA0`) and Adafruit `read16()` repeated-word (`0x80`) protocol |

### Rebuilding `tcs34725.chip.wasm`
Use `scripts/build_tcs34725_chip.sh`. The script safely refuses to overwrite the existing verified binary if a `wasm32-wasi` toolchain (`wasi-sdk` or `clang + wasm-ld + wasi-sysroot`) is not installed. **Do not claim source-to-WASM reproducibility until a local rebuild succeeds and passes Wokwi runtime tests.**

## 4. Batas simulasi

- **Mekanik.** Servo generik merespons PWM virtual. Torsi, arus stall, batas mekanik, kalibrasi endpoint, keseimbangan, dan gerak jeruk memerlukan bukti terpisah. [Model servo Wokwi](https://docs.wokwi.com/parts/wokwi-servo)
- **Daya.** Simbol VCC/GND mewakili net. Charger, kabel, USB-C, terminal, perlindungan, kapasitor, arus lonjakan, brownout, kestabilan suplai, dan rating konektor membutuhkan validasi fisik. [Panduan fisik](04-wiring.md#4-checklist-pra-daya-dan-validasi-terpisah)
- **Pembagi dan sensor.** Resistor menunjukkan topologi pembagi untuk perakitan. Wokwi menyediakan simulasi analog terbatas. Tegangan 3,125 V merupakan hitungan nominal dari baseline. Ukur level dan transien ECHO pada bench sebelum GPIO18 disambung. TCS menerima slider RGBC. HC-SR04 memberi durasi ECHO berdasarkan jarak virtual, tanpa memvalidasi geometri EC-01 atau optik. [Resistor Wokwi](https://docs.wokwi.com/parts/wokwi-resistor) · [HC-SR04 Wokwi](https://docs.wokwi.com/parts/wokwi-hc-sr04)
- **Bukti.** Lint memeriksa tipe dan bentuk endpoint. Pemeriksaan graph memeriksa netlist dan posisi pemasangan. Build memeriksa firmware. Runtime dan bench dilaporkan terpisah pada [laporan assembly](../../artifact/005-wokwi-assembly-reference/001-implementation-report.md).
