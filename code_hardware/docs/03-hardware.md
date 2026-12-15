# 03 — Hardware Baseline, Dependencies & Engineering Analysis

This document summarizes the verified electronic baseline derived from the Official Assignment, Modul 14 & 15, and **Revision D Simplified (`REV D-S v1.2 EC-01`)**.

## 1. Approved Procurement and Academic Display Requirement

The locked 19-item list and purchase specifications are maintained in [PROJECT_BASELINE.md §2](../../PROJECT_BASELINE.md#2-hardware-baseline--locked). Use the approved Infinix charger at nominal 5 V / 3 A through a USB-C female screw terminal with built-in CC. Assemble without solder or an extra switch. See [04 — Wiring & Power](04-wiring.md) for the wiring and power checks.

The physical OLED/LCD is deferred from MVP v1. The local display and synchronized Blynk output remain part of the PAS requirements. Earlier references to a GPIO 27 hatch interlock, an RTC and extra indicators are outside the approved procurement list.

## 2. Servo Selection Rationale (Soal Tahap 4)

- **Servo S1 — SG90 (Main Release Gate + `S-P09B` Dual Stopper Pins)**:
  - Lightweight acrylic boom + 2× nylon pins (`~22 g`), aided by a `12°` beveled stopper block (`S-P08B`) that absorbs ~52% of downhill fruit force off the servo spline.
  - Simulator worst-case torque budget: `0.365 kgf·cm` vs SG90 25%-derated torque `0.45 kgf·cm` (`SF ≈ 1.23×` derated / `~4.9×` stall).
- **Servo S2 — MG996R Metal Gear + 25T Aluminum Horn (Three-Way Sweeping Guide)**:
  - Steers a wider acrylic sweeping chute (`174 mm` long) guiding oranges up to `Ø90 mm / 300 g` across three positions (`W1`, `W2`, `W3`).
  - SG90 plastic gears cannot withstand lateral fruit impact torque on the guide chute; MG996R + plywood collar (`S-P10C`) provides metal-gear durability and high holding torque.
  - Because MG996R surges `1.8–2.5 A` during start/stall, Rail B supplies servo power through its own 5 V positive feed and shares the logic ground.

## 3. EC-01 Size Sensor Geometry & Diameter Formula Derivation

> **Status**: `SIMULATOR BASELINE — REQUIRES PHYSICAL CALIBRATION`
> Legacy vertical top-mount constant `d0 = 140 mm` (from `REV D-S v1.1`) is **RETIRED** and must **NOT** be used.

In `REV D-S v1.2 (EC-01)`, the HC-SR04 mounts on an elevated upper-right cantilever (`S-P06A/B/C`) positioned `+67.7 mm` outside the 4" PVC outer diameter, aimed through a `+67.8°` PVC cutout toward the bottom-center resting contact point $P_{\text{ref}}$ of the fruit inside the PVC bore:

- **Angle definition**: $\alpha = 35.0^\circ$ measured from the ramp normal (equivalently $55.0^\circ$ elevation above the ramp deck).
- **Baseline empty-bore reference distance**: $d_0 = 165.0\text{ mm}$ from the ultrasonic transducer face $S$ to $P_{\text{ref}}$ (all units strictly in **mm**; divide by `10.0` only when exporting `diameter_cm`).

### Analytical Derivation (For Reference Before Phase 2/5 Implementation — NOT Coded in Phase 0)
For an idealized sphere of radius $R = D/2$ resting on $P_{\text{ref}}$ directly along the ramp normal $\hat{n}$:
1. Transducer center position relative to $P_{\text{ref}}$: $\vec{S} = (d_0 \sin\alpha,\; d_0 \cos\alpha)$.
2. Sphere center position relative to $P_{\text{ref}}$: $\vec{C} = (0,\; R)$.
3. Distance from transducer face $S$ to nearest surface point of the sphere:
   $$d = \|\vec{S} - \vec{C}\| - R = \sqrt{(d_0 \sin\alpha)^2 + (d_0 \cos\alpha - R)^2} - R$$
4. Rearranging $(d + R)^2 = d_0^2 - 2 d_0 R \cos\alpha + R^2$ cancels $R^2$ cleanly, yielding the exact closed-form inverse for $D = 2R$:
   $$D_{\text{est}} = \frac{d_0^2 - d^2}{d + d_0 \cos\alpha}$$

*Analytical simulator reference checkpoints (ideal spheres, $\alpha = 35^\circ$, $d_0 = 165\text{ mm}$)*:
- Empty bore ($D = 0$): $d = 165.0\text{ mm}$
- `Ø50 mm`: $d \approx 120.2\text{ mm}$
- `Ø70 mm`: $d \approx 102.8\text{ mm}$
- `Ø90 mm`: $d \approx 85.7\text{ mm}$ (always $\ge 65\text{ mm}$ beyond the `20 mm` HC-SR04 dead zone)

**Physical Calibration Mandate**: Real oranges are oblate, irregular, and acoustically absorbent; mounting tolerances shift both $d_0$ and $\alpha$. Before using this formula in production firmware, benchmark against Vernier calipers on $\ge 9$ real oranges (Soal Tahap 3) and calibrate $d_0$, $\alpha$, and any empirical offset/slope.

## 4. Power Protection and Historical Design

Earlier Figma sheets `DS-1301`, `DS-1502`, `E-004`, `DS-1302` and `QA-FINAL-007` show a barrel jack, a switch or a 3 A/4 A external fuse. These are historical designs. The approved USB-C path may operate without an external fuse only after adaptor overcurrent/short-circuit protection and the ratings of the actual cable, connectors and wiring are verified. If evidence is insufficient or a check fails, keep the assembly out of service and bring the result to Doni. [PROJECT_BASELINE.md §2](../../PROJECT_BASELINE.md#2-hardware-baseline--locked)

The previous simultaneous-stall estimate reached approximately 3.27 A for the two servos and HC-SR04. Treat it as a design risk. Verify actual Rail B voltage and current under the intended sequence and load in a separately approved bench session.

## 5. Pinned PlatformIO Dependencies

Verified compatible with `platform = espressif32@8.0.0` (Arduino-ESP32 `v3.3.12`):

| Library | Pinned Version | Role | Rationale |
|---|---|---|---|
| `adafruit/Adafruit TCS34725` | `1.4.4` | Legacy TCS34725 fixture dependency | Preserved for the integrated smoke fixture. Stage 1 uses Arduino Wire directly. |
| `adafruit/Adafruit BusIO` | `1.17.4` | Low-level I²C abstraction | Required dependency of Adafruit sensor & display libraries |
| `adafruit/Adafruit SSD1306` | `2.5.18` | 0.96" OLED display driver | Standard I²C (`0x3C`) driver for `128×64` monochrome SSD1306 |
| `adafruit/Adafruit GFX Library` | `2.0.0` | Graphics primitives | Required rendering core for `Adafruit SSD1306` |
| `madhephaestus/ESP32Servo` | `6.0.0` | ESP32 LEDC hardware PWM servo control | Compatible with Arduino-ESP32 v3.x LEDC API (verified via clean build) |
| `blynkkk/Blynk` | `1.4.0` | Blynk Cloud IoT client | Required for Phase 14 cloud telemetry (`V0–V14`); unused in Phase 0 runtime |

**Intentionally omitted**: TensorFlow Lite Micro (unnecessary because exported Random Forest uses plain C/C++ inference code), duplicate WiFi/I²C libraries (uses built-in Arduino-ESP32 `WiFi` & `Wire`).
