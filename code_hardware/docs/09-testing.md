# 09 — Hardware Smoke Tests & Academic Testing Protocol

> **Integrity Rule**: Never fabricate test results. Keep **Wokwi Simulation**, **OpenGL 3D Simulation**, and **Physical Hardware** results strictly separated.

## 1. Separate Hardware Smoke Tests (`test/hardware/`)

All smoke tests are completely excluded from `[env:esp32doit-devkit-v1]` and exercise individual hardware paths. Smoke 03 through 07 use the corresponding firmware drivers.

| Env Name | File | Purpose | Key Verification |
|---|---|---|---|
| `smoke_01_esp32` | `test/hardware/smoke_01_esp32.cpp` | ESP32 boot, clock, free heap, Serial heartbeat | Output at `115200` baud |
| `smoke_02_i2c_scan` | `test/hardware/smoke_02_i2c_scan.cpp` | Shared I²C bus scan (`GPIO 21/22`) | Detects TCS34725 at `0x29`. The fixture also reports OLED at `0x3C`. |
| `smoke_03_tcs34725` | `test/hardware/smoke_03_tcs34725.cpp` | Stage 1 init, raw RGBC, uptime and error output | Vary Wokwi slider inputs and check digital clipping. |
| `smoke_04_hcsr04` | `test/hardware/smoke_04_hcsr04.cpp` | Stage 2 driver, raw mm or error code at 500 ms cadence | Compare known distance, exercise ECHO timeout, then verify recovery at the next scheduled ping |
| `smoke_05_oled` | `test/hardware/smoke_05_oled.cpp` | Stage 3 renderer with synthetic data and shared I²C | Check both text frames in the academic fixture and look for `TCS34725 RGBC valid after OLED` |
| `smoke_06_servo_s1` | `test/hardware/smoke_06_servo_s1.cpp` | Stage 4 SG90 gate on `GPIO 23` | Disarmed `INPUT` at startup. Driver mode uses `ARM 0`, then `OPEN`/`CLOSE`. |
| `smoke_07_servo_s2` | `test/hardware/smoke_07_servo_s2.cpp` | Stage 4 MG996R guide on `GPIO 19` | Disarmed `INPUT` at startup. Driver mode uses `ARM 0`, then `W1`/`W2`/`W3`. |
| `smoke_08_integrated` | `test/hardware/smoke_08_integrated.cpp` | All peripherals initialized in one build | Confirms zero GPIO/I²C/LEDC conflict; servos disarmed at boot |
| `native` | `test/native/` | Contract invariants and color, size, display and actuator driver suites | Run `pio test -e native` for all suites. |

Smoke 03 retains periodic raw RGBC output. Send `A` for one standard averaged batch with elapsed time and uptime, or `R` to reinitialize after an I²C error. During authorized bench work, record individual exposure data and STATUS/ENABLE timing from the I²C trace. Smoke 04 retains its 500 ms raw interval. Send `SIZE <d0_mm> <alpha_deg> <dmin_mm> <dmax_mm>` for a single candidate profile comparison with an explicit chamber window. The output includes the candidate parameters and result, and waits 500 ms before resuming the raw schedule, including after errors. These commands are fixture-only and carry no approved physical profile. [Stage 5B protocol and capture templates](../../artifact/006-stage-05-calibration/final/empirical-protocol.md)

Build the academic fixture from `code_hardware/` with `pio run -e smoke_05_oled`. Run `wokwi-cli simulation/wokwi/fixtures/smoke_05_oled` where runtime is available. The [fixture](../simulation/wokwi/fixtures/smoke_05_oled/diagram.json) alternates a simulated online status frame and an offline summary every two seconds, with a color read after each frame. Serial confirms frame submission and color reads. Visually verify the display in Wokwi for clipping and layout. Physical OLED remains outside the MVP BOM.

For smoke 06/07, `DETACH` or `STOP` requests disarm. To exercise manual-angle commands, disarm first and send `CAL ARM 0`, then `ANG <deg>` for S1 or `MECH <deg>` for S2. Manual mode uses the same provisional limits, mapping and slew. Calibration on hardware requires a separately approved bench procedure.

ESP32Servo 6.0.0 may log a failed duplicate attach after its first LEDC attach succeeded. Read the smoke harness's `ARMED` or `ARM failed` after its route check. Verify the actual pulse independently on the bench.

### Mandatory Physical Servo Safety Procedure (Before Running `smoke_06`, `smoke_07`, or `smoke_08` on Physical Hardware)
1. **Mechanically detach servo horns** from S1 (boom gate `S-P09`) and S2 (sweeping chute `S-P11`) before powering Rail B for the first time.
2. Verify Rail B USB-C 5 V terminal polarity and common star GND continuity with a multimeter. [Wiring](04-wiring.md)
3. Verify boot output and the first pulse on approved bench instrumentation. Smoke setup keeps the servo GPIO as `INPUT` and leaves `attach()` to the explicit arm command.
4. Issue `ARM 0` via Serial Monitor only when hands and mechanisms are clear; verify smooth horn rotation direction (`kServoS1InvertedMount` / `kServoS2InvertedMount`) and physical endpoints before re-attaching horns.
5. Keep the charger plug accessible so Rail B power can be disconnected on binding or buzzing.

### Native regression gate

Run both commands from the repository root.

```bash
pio test --project-dir code_hardware -e native
bash code_hardware/scripts/verify_native_sanitizers.sh
```

The sanitizer script reuses the native PlatformIO suite and installed GCC/Unity tooling. It instruments compilation and linking with ASan and UBSan in a disposable native build directory. It enables host leak detection and stops on sanitizer findings. Record ordinary and instrumented results separately. Coverage is limited to executed host paths and test doubles. ESP32 targets, vendor peripheral behavior and physical timing require their own evidence. [STD-TEST-08](../../PROJECT_BASELINE.md#11-standar-cakupan-dan-penerimaan-pengujian)

For Stage 6, `pio test --project-dir code_hardware -e native -f native/test_measurement_acquisition` runs the acquisition suite on its own. It includes scripted timing faults and native integration with the Stage 5A drivers and their existing shims. The sample output is labeled `SYNTHETIC`. Publish cutoff, actual callback return time, ESP32 build and physical validation are tracked separately. [Executed Stage 6 matrix](../../artifact/007-stage-06-measurement-acquisition/004-verification-results.md)

---

## 2. Official Academic Calibration & Testing Protocol (Phase 5 & Phase 17–18)

OLED/LCD is deferred from MVP v1 bench assembly (`08 SKIPPED` is valid during MVP-only hardware checks), **but physical local OLED/LCD output synchronized 100% with Blynk Mobile & Web dashboards remains MANDATORY for PAS academic acceptance (`AT-04` and `AT-05`)**. Academic acceptance stays **`BLOCKED`** without physical local display evidence.

### A. Mandatory Physical Calibration Checklist
1. **Color Sensor Calibration (TCS34725 — Soal Tahap 2)**:
   - Measure **white reference** (matte white target) and **black/dark reference** (matte-black PVC interior with LED ON) inside the assembled optical hood.
   - Verify digital clipping headroom against the limit derived from ATIME and check analog/optical headroom on real skins. Record the exposure and gain chosen from the measurements.
   - Measure real sample oranges (10× reading & average per orange) across all 3 maturity classes.
2. **Size Sensor Calibration (HC-SR04 EC-01 — Soal Tahap 3)**:
   - Measure actual empty-bore distance $d_0$ and mounting angle $\alpha$ on the assembled right-cheek cantilever (`S-P06A/B/C`).
   - Measure real oranges with a **Vernier caliper / ruler** (ground truth diameter in `mm`) vs HC-SR04 5× median raw distance; calibrate the EC-01 inverse diameter equation and determine final `Kecil / Sedang / Besar` boundaries.
3. **Physical Servo Calibration (Soal Tahap 4)**:
   - Calibrate exact microsecond/angle endpoints for S1 (`Closed` & `Open +90°` clear of `Ø90 mm`) and S2 (`W1 Mentah`, `W2 Setengah Matang`, `W3 Matang`) on the assembled ramp.
   - Verify smooth ramping (no jerk) and `1–2 s` settle hold (`1200 ms` nominal) so slow oblate oranges drop cleanly into bins without gate collisions.

### B. Official Assignment & Lecturer Module Test Matrix

| Test ID | Academic Source | Sample Requirement | Pass / Acceptance Criteria | Result Domain |
|---|---|---|---|---|
| `AT-01` | Soal Tahap 2 | **≥ 9 oranges** (3 Mentah, 3 Set.Mat, 3 Matang) — *Lecturer module stretch target: 10/class* | 10× avg RGBC recorded; thresholds justified; ≥1 misclassification case analyzed & mitigated | `REQUIRES PHYSICAL HARDWARE TEST` |
| `AT-02` | Soal Tahap 3 | **≥ 9 oranges** of varied sizes | Caliper/ruler diameter vs HC-SR04 table; cleanly distinguishes `Kecil / Sedang / Besar`; business rule (`Matang + Kecil → W3 Ekonomis`) verified | `REQUIRES PHYSICAL HARDWARE TEST` |
| `AT-03` | Soal Tahap 4 | S1 & S2 mechanical sweep | 3 bin positions accurate; smooth motion (no jerk); `1–2 s` hold verified; Rail B `V_load` meets installed servo minimum under load (TowerPro MG996R reference `>= 4.80 V` plus meter uncertainty margin, never below unit datasheet minimum) | `REQUIRES PHYSICAL HARDWARE TEST` |
| `AT-04` | Soal Tahap 5 | **15 consecutive oranges** | End-to-end automated sorting; physical local OLED/LCD display & Blynk Mobile/Web dashboards match **100%** (screenshots + video; missing display evidence keeps `AT-04` **`BLOCKED`**) | `REQUIRES PHYSICAL HARDWARE TEST` |
| `AT-05` | Soal Tahap 5 | Mid-run WiFi disconnect | Disabling router/hotspot does NOT stop sorting; physical local OLED/LCD flips to `[OFFLINE]` and counts accurately locally (missing display evidence keeps `AT-05` **`BLOCKED`**) | `REQUIRES PHYSICAL HARDWARE TEST` |
| `AT-06` | Soal Tahap 6 | **≥ 30 NEW independent oranges** (10 Mentah, 10 Set.Mat, 10 Matang) | Compute $\text{Accuracy} = (\text{Correct} / 30) \times 100\%$; fill honest **3×3 Confusion Matrix**; analyze **≥ 3 major error sources** & mitigations | `REQUIRES PHYSICAL HARDWARE TEST` |
| `AT-07` | Lecturer Module | Mixed field batch (varied cultivars/lighting) | Document real-world robustness and failure modes honestly in BAB 5 | `REQUIRES PHYSICAL HARDWARE TEST` |

### C. Strict Dataset Separation Policy (Anti-Data-Leakage)

| Dataset Split | Purpose | Strict Isolation Rule |
|---|---|---|
| **1. Calibration Set** | White/black reference + initial RGB threshold & HC-SR04 caliper curve | Separate from final 30-orange accuracy test |
| **2. AI Training Set** | Random Forest training in Google Colab (AI sub-team) | Separate from validation & final test sets |
| **3. AI Validation Set** | Hyperparameter & feature selection (cross-validation / holdout) | Never tuned on final test oranges |
| **4. Official Final Test Set** | **30 brand-new oranges** (10 per maturity class) for Soal Tahap 6 | **NEVER seen during calibration or RF training** |

### D. Official 3×3 Confusion Matrix Template (Fill ONLY During Physical `AT-06`)

| Actual \ Predicted | Pred: Mentah (`0`) | Pred: Set. Matang (`1`) | Pred: Matang (`2`) | Unknown (`-1`) | Recall (%) |
|---|---:|---:|---:|---:|---:|
| **Actual: Mentah (10)** | `[ TBD ]` | `[ TBD ]` | `[ TBD ]` | `[ TBD ]` | `[ TBD ]` |
| **Actual: Set. Matang (10)** | `[ TBD ]` | `[ TBD ]` | `[ TBD ]` | `[ TBD ]` | `[ TBD ]` |
| **Actual: Matang (10)** | `[ TBD ]` | `[ TBD ]` | `[ TBD ]` | `[ TBD ]` | `[ TBD ]` |
| **Precision (%)** | `[ TBD ]` | `[ TBD ]` | `[ TBD ]` | — | **Acc: `[ TBD ]%`** |
