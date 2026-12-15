# Orange Sorter — Interactive 3D Engineering Simulator (`REV D-S v1.2-SIM | EC-01 + Multi-Class`)

Desktop C++17 / Modern OpenGL 3.3 Core engineering CAD inspection and 6-DOF rigid-body physics simulator based on the audited **Revision D Simplified (`REV D-S v1.1`)** baseline plus the **EC-01 Mechanical Chamber Upgrade (`REV D-S v1.2-SIM`)** and **Independent Multi-Class Sorting Simulation**.

> **Design Sync Status**: Figma page **`Revision D Simplified` (`32:2`)** is now **100% SYNCHRONIZED (`REV D-S v1.2 EC-01`)** with [`config/geometry.json`](config/geometry.json). Pages `Revision D` (`00–11`) and `99 — Archived Revisions` remain untouched. See [`docs/CHANGE-REGISTER.md`](docs/CHANGE-REGISTER.md) for the complete revision record.

## Key Engineering Features (`v1.2-SIM`)
- **EC-01 Revised Measurement Chamber**:
  - **Elevated Upper-Right Side HC-SR04** mounted on a rigid right-cheek cantilever tower (`α = 35.0°` from top / `55°` elevation on `+X`, `d0 = 165.0 mm`, `+67.7 mm` outside PVC OD, `+65.7 mm` min margin above 20 mm dead zone — zero fruit contact!).
  - Exact closed-form inverse diameter measurement: `D_est = (d0² - d²) / (d + d0·cos(35°))` verified to `< 0.0001 mm` analytical accuracy across `Ø50–Ø90 mm`.
  - **Gate-Integrated Dual Rounded Stopper Pins (`S-P09B`)**: `2× Ø11 × 16 mm` smooth dome-capped nylon/PTFE bumper pins at `X = 189 ± 14 mm` (outer span `39 mm < Ø50 mm` min orange) rigidly attached to the upstream face of Main Gate `S-P09` — zero extra actuators, self-centers every orange (`|dX| < 0.06 mm`), and retracts cleanly **OUTWARD** (`minX = 254.5 mm`, `+15.0 mm` WC clear of Ø90) together with `S-P09`.
- **Independent Multi-Class Simulation & FIFO Queue**:
  - **1-Click Color-Coded Top Bar & Hotkeys**: `+ Mentah (1)`, `+ Set.Mat (2)`, `+ Matang (3)`, `+ 3-Mix (4)`, `+ 9-Full (9)` — strictly 1 fruit per cycle with a **60-slot FIFO queue** that never drops clicks while busy.
  - **100% Independent Maturity & Size**: Maturity (`Mentah`, `Setengah Matang`, `Matang`, `Random`, `Cycle`) and Size (`Kecil 55 mm`, `Sedang 70 mm`, `Besar 85 mm`, `Custom 50–90 mm`, `Random 52–88 mm`) are decoupled everywhere — all 9 combinations supported with reproducible `std::mt19937` seed.
  - **Strict Statistical Integrity**: Separates **Synthetic Classification Accuracy (`classCM[3][3]`, labeled SCRIPTED/MOCK)**, **Mechanical Routing Accuracy (`mechCM[3][3]`)**, and **End-to-End Sorting Accuracy**, never dropping jammed, dropped-outside, timeout, wrong-bin, or unclassified fruits from denominators.
- **Full 3D CAD Inspection & Honest 6-DOF Physics**:
  - Hollow 4" Class D PVC pipe (`ID 107.8 mm`) with actual `+67.8°` upper-right `80×74 mm` ultrasonic window & `60°` left `24×24 mm` TCS34725 cutout, plus 3 hollow 5-wall commercial bins with dynamic multi-body orange settling.
  - Dual Orbit / First-Person Free Camera + **16 Preset Views** (incl. `EC-01 Side HC-SR04`, `S1 Gate & Stopper`, `Tunnel Interior`), 3-axis cross-section clipping, 3D floating fruit telemetry label, exploded view, and 32-step assembly mode.

## Quick Start (Arch Linux)
```bash
sudo pacman -S --needed base-devel cmake ninja glfw glew glm
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure -V
./build/orange_sorter_sim
```
See [`docs/CHANGE-REGISTER.md`](docs/CHANGE-REGISTER.md), [`docs/BUILD.md`](docs/BUILD.md), [`docs/CONTROLS.md`](docs/CONTROLS.md), [`docs/GEOMETRY.md`](docs/GEOMETRY.md), [`docs/SIMULATION.md`](docs/SIMULATION.md), and [`docs/ENGINEERING-QA.md`](docs/ENGINEERING-QA.md).
