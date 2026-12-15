# Simulation Architecture, EC-01 Sensor Math & Statistical Integrity (`REV D-S v1.2-SIM`)

## 1. Rigid-Body Physics vs Demonstration Mode
- **Physics Simulation Mode (Default)**:
  - Fixed deterministic timestep **`dt = 1/240 s` (`4.167 ms`)**, independent of display FPS and playback speed (`0.1×–5×`).
  - Strict unit boundary: CAD geometry (`mm`) → SI meters (`m`) on physics entry → `mm` on render.
  - 6-DOF dynamic fruit state (`pos`, `vel`, quaternion `orient`, `omega`, `mass`, oblate inertia tensor, gravity `g = 9.81 m/s²`, Coulomb sliding friction, rolling resistance `0.075`, low-restitution orange-peel damping).
  - Analytical **hollow-cylinder bore constraint** (`ID = 107.8 mm`) for the 4" PVC pipe — oversized fruits (`D > ID`) honestly wedge and jam.
  - **Live-Synced Kinematic Colliders**:
    - S1 Gate Blade OBB (`S-P09`),
    - **2× S1 Rounded Dual-Pin Stopper Capsule Colliders (`S-P09B`)** with `resolveSphereVsCapsule()` self-centering every `Ø50–Ø90 mm` orange on `X = 189 mm` and retracting cleanly outward with `S-P09`,
    - S2 Sweeping Chute Wall OBBs (`S-P11A/B`).
  - **Dynamic Multi-Body Bin Settling**: Settled oranges inside the 3 hollow 5-wall bins (`W1/W2/W3`) physically roll aside and nest under mass-weighted low-restitution (`e = 0.08`) peel-on-peel collisions when subsequent oranges arrive — preventing artificial mid-air freezes or elastic catapults.
  - **Honest Failure Reporting**: Jams, wrong-bin landings, out-of-bin escapes, timeouts, and sensor failures are detected and logged with exact `(X, Y, Z)` mm coordinates — never teleported or suppressed.
- **Demonstration Mode**: Deterministic trajectory playback explicitly labeled `Non-Physics`.

## 2. EC-01 Elevated Side HC-SR04 Measurement Model
- Sensor transducer face is positioned on the `+X` upper-right cantilever at `α = 35.0°` from ramp normal (`55°` elevation above ramp deck), `d0 = 165.0 mm` from bottom-center reference `P_ref = (189.0, 403.0, h = 3.1 mm)` (`+67.7 mm` outside 4" PVC OD).
- Live distance `d` is computed from the elevated HC-SR04 transducer face to the nearest point on the dynamic physics fruit sphere (`d = 120.2 mm` for `Ø50`, `102.8 mm` for `Ø70`, `85.7 mm` for `Ø90` — always `>= +65.7 mm` beyond the `20 mm` ultrasonic dead zone!).
- Exact closed-form inverse diameter formula for a sphere resting on `P_ref`:
  ```
  D_est = (d0² - d²) / (d + d0 · cos(35°))
  ```
  Recovers `50.00 / 70.00 / 90.00 mm` to `< 0.0001 mm` analytically and classifies `Kecil (<6.0 cm)` / `Sedang (6.0–8.0 cm)` / `Besar (>8.0 cm)`.

## 3. FIFO Input Queue & Independent Multi-Class Generation
- **60-slot FIFO Queue**: Clicking `+ Mentah`, `+ Set.Mat`, `+ Matang`, `3-Mix`, `9-Full (3×3)`, `15-Mix`, or `30-Mix` while a cycle is running queues fruits reliably without dropping clicks; strictly 1 orange enters the chamber per cycle. Overflow past 60 shows a live `FULL` warning.
- **Strict Independence of Maturity and Size**: Maturity (`Mentah / Set.Matang / Matang / Random / Cycle`) and Size (`Kecil 55 / Sedang 70 / Besar 85 / Custom / Random`) are decoupled across UI, hotkeys, and batch generators (`std::mt19937` with user-configurable seed).

## 4. Separated Statistical Integrity (Diagnostics Tab)
Three distinct metrics are reported side-by-side and **never** drop failed fruits from their denominators:
1. **Synthetic Classification Accuracy (`classCM[3][3]`)**: `classCorrect / totalFruits`, explicitly labeled `[SCRIPTED / MOCK]` (not physical ML accuracy!).
2. **Mechanical Routing Accuracy (`mechCM[3][3]`)**: `mechCorrect / mechAttempted` (`commandedBin` vs `actualLandedBin`).
3. **End-to-End Sorting Accuracy**: `endToEndCorrect / totalFruits` (accounts for every `WrongBin`, `Jammed`, `DroppedOutside`, `Timeout`, and `Unclassified` fruit!).

## 5. Explicit Simulation Limitations (Engineering Integrity Disclosure)
1. **Numerical Model ≠ Physical Validation**: Passing simulation verifies geometry, kinematics, and rigid-body dynamics under idealized assumptions; it does **NOT** replace physical testing with 30 real oranges.
2. **Synthetic Sensor Readings & Mock Classifier**: TCS34725 RGBC and HC-SR04 readings are synthetic (`isSimulatedData = true`) and evaluated by `MockThresholdClassifier` (`Synthetic / Scripted Mock Adapter (NOT Real AI)`) behind `IOrangeClassifier`.
3. **Illustrative Cones**: 3D ultrasonic and TCS34725 cones visualize geometric envelopes, not acoustic diffraction or radiometric ray tracing.
4. **Local Dashboard Only**: Simulates Virtual 128×64 OLED and Online/Offline telemetry without requiring live Blynk Cloud credentials.
