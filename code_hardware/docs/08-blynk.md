# 08 — Blynk Cloud Contract & Dashboard Design

> **Phase 0 Scope**: Contract, templates, and documentation ONLY. Do **NOT** connect to live Blynk Cloud or send production telemetry during Phase 0.

## 1. FINAL Unified Virtual Pin & Datastream Contract (`V0–V14`)

This is the **SINGLE active Blynk mapping** for the entire project (`include/config/BlynkConfig.hpp`), preserving `V0–V4` from **Modul 14 Slide 8 & Slide 21** and extending `V5–V14` to cover every requirement in the **Official Assignment (Bagian B & Tahap 5)** and **Modul 15**.

| VPin | Datastream Name | Type | Range / Values | Direction | Primary Widget(s) | Origin |
|---|---|---|---|---|---|---|
| `V0` | Red | `Integer` | `0 .. 65535` *(or `0..255` cal)* | ESP → Cloud | Value Display + SuperChart | Modul 14 Slide 8/21 (Preserved) |
| `V1` | Diameter cm | `Double` | `0.0 .. 15.0` | ESP → Cloud | Gauge + Value Display + SuperChart | Modul 14 Slide 8/21 (Preserved) |
| `V2` | Maturity Category ID | `Integer` | `-1 .. 2` (`-1` Unk, `0` Mentah, `1` Set.Mat, `2` Matang) | ESP → Cloud | Value Display / Label (Enum) | Modul 14 Slide 8/21 (Preserved) |
| `V3` | Matang Counter | `Integer` | `0 .. 9999` | ESP → Cloud | Value Display + SuperChart | Modul 14 Slide 8/21 (Preserved) |
| `V4` | Auto Mode | `Integer` | `0` (Pause) / `1` (Auto) | Cloud → ESP | Switch | Modul 14 Slide 8/21 (Preserved) |
| `V5` | Green | `Integer` | `0 .. 65535` *(or `0..255` cal)* | ESP → Cloud | Value Display + SuperChart | Soal Resmi (RGB lengkap) |
| `V6` | Blue | `Integer` | `0 .. 65535` *(or `0..255` cal)* | ESP → Cloud | Value Display + SuperChart | Soal Resmi (RGB lengkap) |
| `V7` | System Status | `String` | `READY`, `MEASURING`, `SORTING`, `OFFLINE`, `FAULT` | ESP → Cloud | Label / Value Display | Soal Resmi & SW-002 |
| `V8` | Mentah Counter | `Integer` | `0 .. 9999` | ESP → Cloud | Value Display + SuperChart | Soal Resmi (W1 counter) |
| `V9` | Setengah Matang Counter | `Integer` | `0 .. 9999` | ESP → Cloud | Value Display + SuperChart | Soal Resmi (W2 counter) |
| `V10` | Servo Status | `String` | e.g. `S1:0° \| S2:+35° (W3)` | ESP → Cloud | Label / Value Display | Soal Resmi (Status Servo) |
| `V11` | Event Log | `String` | Per-fruit CSV / formatted line + timestamp | ESP → Cloud | Terminal Widget | Soal Resmi (Event Log) |
| `V12` | Size Category | `String` | `Kecil`, `Sedang`, `Besar`, `Unknown` | ESP → Cloud | Label / Value Display | Soal Tahap 3 & Modul 15 |
| `V13` | Business Grade | `String` | `Ekonomis`, `Standar`, `Premium`, `N/A` | ESP → Cloud | Label / Value Display | Soal Tahap 3 Business Rule |
| `V14` | System Ready Indicator | `Integer` | `0` (OFF) / `1` (ON) | ESP → Cloud | LED Widget | Soal Bagian B (LED widget) |

*(Note: RGB value range on `V0/V5/V6` will be aligned with the final calibrated RGB representation chosen in Phase 5 — raw 16-bit vs 0–255 calibrated integer.)*

## 2. Blynk Plan & Widget Availability Audit (Free Plan)

Before locking the deployment dashboard in Blynk.Console, review verified **Blynk Free Plan** constraints (`docs.blynk.io`):

| Capability | Blynk Free Plan Limit | Impact on `V0–V14` Design |
|---|---|---|
| Datastreams per Template | Up to **50** datastreams *(legacy accounts may differ — verify in your Blynk.Console!)* | `V0–V14` uses **15 datastreams** — fits comfortably within 50. |
| Devices / Templates | Up to **5 devices**, **10 templates**, **1 user** | Sufficient for 1 ESP32 + team demo account. |
| Monthly Message Quota | ~**30,000–100,000 messages/month** (tier rules) | **Publish strictly once per completed fruit cycle** (14 writes/fruit → >2,000 fruits/month safely within quota; NEVER write inside `loop()`!). |
| SuperChart Widget | Available on Web & Mobile; **1-week historical retention** on Free plan | Supports plotting `V0, V5, V6` (RGB) and `V1` (Diameter) or counters; capture screenshots during live demo before 7-day rollover. |
| Terminal Widget (`V11`) | Available on Free plan, **BUT clears automatically on every app refresh** (persistent scrollback requires Plus/Pro) | Always log complete CSV records to **ESP32 Serial Monitor** as the permanent local record for BAB 5 report, and screenshot Blynk Terminal live during the 15-fruit integration test! |
| Web & Mobile Dashboards | Both supported, configured separately using the same `V0–V14` datastreams | Build compact layouts for both Laptop (Web Console) and Phone (Blynk Mobile App). |

> [!NOTE]
> **Pre-Deployment Check (Phase 14)**: Verify your actual student Blynk account's active datastream/widget quota in `blynk.cloud` before creating the final template. If a legacy free-tier account imposes a lower widget cap, prioritize `V0–V11` + `V14` on Mobile and place all `V0–V14` on Web Console.

## 3. Dashboard Blueprint (Laptop Web Console & Mobile App)

### Web Console Layout (Laptop — `blynk.cloud`)
- **Top Status Row**: LED `System Ready (V14)` | Label `System Status (V7)` | Switch `Auto Mode (V4)` | Label `Servo Status (V10)`
- **Measurement Row**: Gauge `Diameter cm (V1)` | Value Displays `R (V0)`, `G (V5)`, `B (V6)` | Labels `Maturity (V2)`, `Size Category (V12)`, `Business Grade (V13)`
- **Counters Row**: Value Displays `Mentah W1 (V8)`, `Setengah Matang W2 (V9)`, `Matang W3 (V3)`
- **Analytics & Audit Row**: `SuperChart` (Streams: `V0 Red`, `V5 Green`, `V6 Blue`, `V1 Diameter`) | `Terminal / Event Log (V11)`

### Mobile App Layout (HP — Demo Live)
- **Header Bar**: LED `V14` + Status `V7` + Switch `Auto Mode (V4)`
- **Hero Summary**: `Maturity (V2)` + `Size (V12)` + `Grade (V13)` + `Servo (V10)`
- **Sensor Row**: Gauge `Diameter (V1)` + Value Displays `R (V0)`, `G (V5)`, `B (V6)`
- **Counters Row**: `W1 Mentah (V8)` | `W2 Set.Mat (V9)` | `W3 Matang (V3)`
- **Bottom Section**: `SuperChart (V0, V5, V6, V1)` + `Terminal Log (V11)`

## 4. Credential Security & WiFi Environment Differences

- **Template file (committed)**: `include/config/Secrets.hpp.example`
- **Actual secret file (gitignored)**: `include/config/Secrets.hpp` — NEVER commit WiFi passwords or `BLYNK_AUTH_TOKEN` to Git!

| Setting | Wokwi Simulation | Physical ESP32 Hardware |
|---|---|---|
| WiFi SSID | `"Wokwi-GUEST"` | Lab / Hotspot SSID (2.4 GHz ONLY — ESP32 does not support 5 GHz!) |
| WiFi Password | `""` (empty, open) | Actual WPA2 password in local `Secrets.hpp` |
| WiFi Channel | Channel `6` (`WiFi.begin("Wokwi-GUEST", "", 6)`) | Auto channel |
| Network Behavior | Virtual Wokwi WiFi gateway | Real RF environment; must handle drops gracefully |

## 5. Offline-First & Timestamp Contract (Phase 13–15)

- **Offline Resilience (Soal Tahap 5)**: Local sorting, OLED display, counters, and Serial CSV logging MUST continue uninterrupted when WiFi disconnects. `CloudClient::tick()` only runs `Blynk.run()` when `WiFi.status() == WL_CONNECTED` and retries connection non-blockingly in `IDLE` every `kWifiReconnectIntervalMs` (`15 s` provisional).
- **Timestamp Policy**: Online mode syncs WIB (`UTC+7`) via NTP (`pool.ntp.org`); offline mode before first NTP sync logs monotonic `uptimeMs` honestly (ESP32 has no battery-backed RTC on board).

## 6. Change Register vs Figma & Modul 15

| Source | Previous Virtual Pin Mapping | Difference vs Final `V0–V14` | Sync Action (Post-Phase 0) |
|---|---|---|---|
| **Modul 14 Slide 8 & 21** | `V0` Red, `V1` Diam, `V2` Cat, `V3` Matang Cnt, `V4` Auto Mode | **100% PRESERVED** (`V0–V4` identical) | None required |
| **Figma `SW-002` (Rev D)** | `V0–V11` matching `V0–V11` above | Final contract adds `V12` (Size Category), `V13` (Business Grade), `V14` (Ready LED) | Update Figma `SW-002` after Phase 0 |
| **Figma `DS-1801` (Rev D-S)** | Used `V0–V2`=RGB, `V3`=Diam, `V4`=Size, `V5`=Class+Grade, `V6–V8`=Counters, `V9`=Servo, `V10`=Health, `V11`=Log, `V12`=Reset (omitted Auto Mode `V4`) | **Superseded** by Final `V0–V14` to preserve Modul 14 `V0–V4` compatibility and include Auto Mode + Ready LED | Synchronize Figma `DS-1801` after Phase 0 (do NOT edit Figma during Phase 0) |
| **Modul 15 Slide 12** | Reference size/grade example datastreams | Integrated cleanly into `V12` (Size Category) and `V13` (Business Grade) without breaking Modul 14 `V0–V4` | Documented in report BAB 3 |
