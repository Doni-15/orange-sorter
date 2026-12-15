# Geometry Reconciliation Report (`REV D-S v1.2-SIM — EC-01 Upgrade`)

All 3D solid meshes, kinematic transforms, and physics colliders are generated programmatically from [`config/geometry.json`](../config/geometry.json). Units: **millimeters (mm)** in right-handed CAD **Z-Up** space (`Origin (0,0,0)` = Front-Left-Bottom outer corner of Baseboard `S-P01`; `+X` Left→Right `0..490`; `+Y` Front→Rear `-45..540`; `+Z` Tabletop→Up `0..345`).

## Baseline (`Figma REV D-S v1.1`) → Simulator (`REV D-S v1.2-SIM / EC-01`) Reconciliation Table

| Component / Parameter | Figma Baseline (`v1.1`) | Simulator (`v1.2-SIM / EC-01`) | `config/geometry.json` Key | Sync Status |
| :--- | :--- | :--- | :--- | :--- |
| Overall Envelope `W × D × H` | `490 × 540 × 345 mm` (`DS-201`) | `490 × 540 × 345 mm` (`Z_max = 330.9 <= 345`) | `envelope.*` | **MATCH** |
| Structural Plywood Thickness | `9.0 mm ±0.8 [DD-01]` (`DS-301`) | `9.0 mm` (all structural plywood parts) | `materials_thickness.plywood_mm` | **MATCH** |
| Ramp Angle, Lip & Deck | `14.0°`, `Y_lip=55`, `Z_lip=92`, `L=495` | Identical (`14.0°`, `360 mm` fruit bay) | `ramp.*` | **MATCH** |
| Hollow 4" Class D PVC `S-P05` | `OD 114 / ID 107.8 / L 165`, `Y=374..534.1`, Top `80×68` | **`Y=376..536.1`** (`+2 mm`), **`+67.8°` Upper-Right `80×74` cutout** | `pvc_tunnel.y_front_mm`, `hc_cutout_angle_deg` | **EC-01 DELTA** |
| HC-SR04 Ultrasonic Mount `S-P06` | Vertical top cap (`α=0°`, `d0=140 mm`) (`DS-502`) | **Elevated Upper-Right Side Cantilever (`α=35°` from top, `d0=165 mm`, `+67.7 mm` outside PVC OD)** | `sensors.hcsr04.elev_angle_from_top_deg`, `d0_perpendicular_mm` | **EC-01 DELTA** |
| HC-SR04 Size Formula | `D = d0 - d` | **`D_est = (d0² - d²) / (d + d0·cos(35°))`** (exact closed-form sphere inversion!) | `SensorSimulator::sampleSize` | **EC-01 DELTA** |
| Measurement Plane `Y_sens` | `398.0 mm` | **`403.0 mm`** (centered on seated Ø70 orange behind `S-P09B`) | `sensors.y_sens_plane_mm` | **EC-01 DELTA** |
| TCS34725 Side Port `S-P07` | `60°` Left wall, `10 mm` setback (`DS-501`) | Preserved (`60°` Left wall, aligned at `Y_sens = 403.0 mm`) | `sensors.tcs34725.*` | **ALIGNED** |
| Servo S1 Gate `S-P09` *(AUD-F03)* | `Y=364, X=252, h=18, 124×34×3`, `18 g` | **`Y_gate = 361.0 mm`** (`-3 mm`), **`S-P09B` dual Ø11×16 rounded pins at `X=189±14 mm`**, `22 g` total | `servo_s1_gate.y_gate_mm`, `stopper_pin_*` | **EC-01 DELTA** |
| Servo S2 Crossbar, Guard & Chute | `S-P10A 378×62×9`, `S-P11`, `S-P14 h=117` | Identical (`S2-Rear-to-Gate = +20.7 nom / +7.3 mm WC PASS`) | `servo_s2_guide.*`, `front_safety_guard.*` | **MATCH** |
| Fixed Dividers `S-P12` & Bins `W1–W3` | `2× 59×40×9`, `3× 114×160×75 mm` hollow | Identical (`15` static bin wall OBBs + dynamic multi-body settling) | `lane_dividers.*`, `bins.*` | **MATCH** |
| Open Electronics Bay `S-P13` | `330×108×9`, `30°` OLED (`DS-1401`) | Identical | `electronics_bay.*` | **MATCH** |

## Formal Change Register
Every EC-01 geometric, BOM, wiring, and firmware impact is documented side-by-side (old vs. new) in [`CHANGE-REGISTER.md`](CHANGE-REGISTER.md). Figma `Revision D Simplified v1.1` remains untouched pending team review.
