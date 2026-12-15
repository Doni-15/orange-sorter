# Engineering Quality Assurance Report (`REV D-S v1.2-SIM — EC-01 + Multi-Class`)

## 1. Environment & Build Verification
- **Target OS / Hardware**: Arch Linux (`7.3.4-arch1-2`), **AMD Radeon 740M Graphics** (`OpenGL 4.6 Core Profile`, Mesa `26.2.7`), `g++ 16.2.1`, `CMake 4.5.0`, `Ninja`.
- **Build Status**: **PASS — ZERO WARNINGS, ZERO ERRORS** (`orange_sorter_sim`, `orange_sorter_logic`, `test_geometry_physics`).
- **Wayland + HiDPI Compatibility**: Verified native Wayland+EGL launch (`GLEW_ERROR_NO_GLX_DISPLAY` handled cleanly) + HiDPI logical-coordinate UI & ray-picking (`ImGui::GetIO().DisplaySize` / `glfwGetWindowSize`).

## 2. Automated CTest Suite Results (`ctest --test-dir build --output-on-failure -V`)
**22 / 22 Automated Engineering Assertions PASSED (`0.02 s`)**:
1. Single Source of Geometry JSON load (`config/*.json`) — **PASS**
2. Baseboard `490 × 540 mm` & Hollow 4" Class D PVC (`ID 107.8, L 165`) preserved from Figma — **PASS**
3. EC-01 Chamber Shift (`Y_gate = 361.0`, `Y_pvc_front = 376.0 mm`), Elevated Side HC-SR04 (`α = 35.0°`, `d0 = 165.0 mm`), and `S-P09B` Dual Rounded Pins (`2× Ø11 mm` at `X = 189 ± 14 mm`) — **PASS**
4. **All 13 Real-Time EC-01 Design Clearances `>= +5.0 mm` Worst-Case** (incl. Stopper-to-PVC `+5.0 WC`, S2-to-Gate `+7.3 WC`, S1 Outward `+15.0 WC`, HC-SR04 Dead Zone `+62.7 WC`, Outside PVC OD `+64.7 WC`, Cutout Rim `+6.5 WC`) — **PASS**
5. **S1 Open (`+90°`) Outward Clearance & 1° Sweep Pinch-Free Check (`0°..90°`)**: Blade `minX = 252.0 mm`, `S-P09B` Pins `minX = 254.5 mm` (`> 234 mm` Ø90 max), pins clear PVC front lip by `+14.33 mm` across full 0°–90° arc — **PASS**
6. **EC-01 Elevated Side HC-SR04 Exact Inverse Diameter Verification**:
   - `Ø50 mm`: `d = 120.23 mm >> 20 mm`, `D_est = 50.00 mm` (`err = 0.000015 mm`), `Kecil` — **PASS**
   - `Ø70 mm`: `d = 102.80 mm >> 20 mm`, `D_est = 70.00 mm` (`err = 0.000015 mm`), `Sedang` — **PASS**
   - `Ø90 mm`: `d = 85.71 mm >> 20 mm`, `D_est = 90.00 mm` (`err = 0.000031 mm`), `Besar` — **PASS**
7. **Closed-Gate Arrest & Dual-Pin Self-Centering**: Both `Ø50` (from `+4 mm` offset) and `Ø90` (from `-4 mm` offset) arrest cleanly behind `S-P09B` (`|dX| = 0.020 / 0.061 mm`, ZERO tunneling) — **PASS**
8. **Physics QA — ALL 9 Full Combinations (`3 Maturities × 3 Independent Sizes [55/70/85 mm]`) via FIFO Queue**:
   - `9 / 9` physically rolled, classified, routed, and settled naturally inside hollow bins `W1:3 / W2:3 / W3:3` (`classCM` & `mechCM` diagonals `3, 3, 3`; `0` wrong, `0` jammed, `0` dropped, `0` timeout) — **PASS**
9. **FIFO Queue Stress & Clean Reset**: Accepted `1 active + 60 queued (61/65)`, cleanly rejected overflow with `queueFullWarning = true`, `resetAll()` cleared state cleanly — **PASS**
10. **Reproducible Seeded `15-Mix` (`5/5/5`) & Size Independence**: Identical sequence across repeated runs for `seed = 1337`; verified sizes vary independently inside every maturity class — **PASS**
11. **Honest Fault Injection A (`fruitStuckInTunnel`, `Ø109.3 > 107.8 ID`)**: `jammedCount = 1`, `End-to-End = 0%` (zero dropped denominator) — **PASS**
12. **Honest Fault Injection B (`servoS2Stalled` at `0°` on Matang)**: Routed honestly into wrong bin `W2`, `mechCM[W3][W2] = 1`, `MechAcc = 0%`, `End-to-End = 0%` — **PASS**
13. **Honest Fault Injection C (`sensorReadFailure`)**: Gate held closed, `unclassifiedCount = 1`, `SyntheticAcc = 0%`, `End-to-End = 0%` — **PASS**

## 3. Visual & Runtime Rendering QA (9 Live OpenGL Screenshots Verified)
All 9 actual framebuffer PNG captures from the live AMD Radeon 740M GPU were visually inspected:
- [`screenshots/01_isometric_cad_ui.png`](screenshots/01_isometric_cad_ui.png) — Complete EC-01 3D CAD assembly, 1-click color-coded Top Bar (`+ Mentah (1)`, `+ Set.Mat (2)`, `+ Matang (3)`, `+ 3-Mix (4)`, `+ 9-Full (9)`), default open `Sorting Sim` panel with independent Maturity/Size/Seed/Batch controls, and 3D dimensions.
- [`screenshots/02_ec01_side_hcsr04_closeup.png`](screenshots/02_ec01_side_hcsr04_closeup.png) — Close-up of EC-01 right-cheek cantilever tower, flush horizontal arm, `35°`-angled plate, HC-SR04 PCB, `+67.8°` PVC cutout, cyan `15°` ultrasonic beam hitting the seated yellow-orange `Set. Matang` fruit, and floating 3D fruit label.
- [`screenshots/03_s1_gate_stopper_closeup.png`](screenshots/03_s1_gate_stopper_closeup.png) — Close-up of closed `S-P09` gate blade + `2×` golden dome-capped rounded `S-P09B` stopper pins gently centering the seated `Ø74 mm` orange with live red OBB + yellow capsule colliders and green contact arrow.
- [`screenshots/04_tunnel_interior_cutaway.png`](screenshots/04_tunnel_interior_cutaway.png) — Live X-axis CAD cutaway (`X = 189 mm`, right half kept) revealing hollow `3.1 mm` PVC wall, real `+67.8°` upper-right ultrasonic cutout, cyan `15°` beam cone, seated orange, and closed `S-P09` + `S-P09B` pin.
- [`screenshots/05_s1_s2_kinematics_swept.png`](screenshots/05_s1_s2_kinematics_swept.png) — Open `+90°` S1 (`S-P09` + golden rounded `S-P09B` pins swung cleanly OUTWARD with synced colliders & green swept arc) + `-35°` S2 sweeping chute + live servo telemetry (`S1 90.0° / 1500 µs`, `S2 -35.0° / 1141 µs`).
- [`screenshots/06_exploded_view_65pct.png`](screenshots/06_exploded_view_65pct.png) — 65% exploded assembly including EC-01 cantilever tower & `S-P09B` pins with blue assembly vectors.
- [`screenshots/07_assembly_mode_step16.png`](screenshots/07_assembly_mode_step16.png) — Interactive Assembly Mode Step 16 highlighting `S-P09` + `S-P09B` in green alongside step instructions.
- [`screenshots/08_physics_9full_combos_bins.png`](screenshots/08_physics_9full_combos_bins.png) — Result of live 6-DOF Physics run of ALL 9 Full Combinations (`3 Maturities × 3 Sizes`): green (`W1`), yellow (`W2`), and orange (`W3`) fruits of `Ø55/Ø70/Ø85 mm` naturally nested inside all 3 hollow bins + Virtual OLED (`W1:03 W2:03 W3:03 (T:09)`).
- [`screenshots/09_diagnostics_confusion_matrices.png`](screenshots/09_diagnostics_confusion_matrices.png) — Diagnostics panel showing separated Synthetic Classification 3×3 Matrix (`[SCRIPTED]`), Mechanical Routing 3×3 Matrix, End-to-End Sorting Accuracy (`100.0% 9/9`, `Fails -> 0`), and all 13 `[PASS]` EC-01 clearance rows.

## 4. Verification Boundary Disclosure
- **Verified in Software**: 0-warning C++17 build, 22/22 CTest geometry/kinematics/sensor/multi-class/fault assertions, live OpenGL 4.6 Core rendering, and visual inspection of all 9 live captures.
- **Still Required on Physical Hardware**: Caliper verification (`DD-01..DD-06`), physical HC-SR04 angled-echo bench calibration with real oranges (`Ø50–Ø90 mm`), physical TCS34725 color calibration + real Random Forest model training, and official 30-orange hardware sorting accuracy test.
