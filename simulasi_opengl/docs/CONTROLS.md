# User Controls & Engineering Inspection Guide (`REV D-S v1.2-SIM`)

## 1. Quick Multi-Class Sorting Hotkeys (Never Drop Clicks While Busy!)
All single-fruit and batch inserts feed a **60-slot FIFO Queue** (strictly 1 fruit processed per cycle). Size is controlled **independently** via `Size Mode` in the `Sorting Sim` panel!

| Hotkey / Top Bar Button | Action |
| :--- | :--- |
| **`1`** or **`+ Mentah (1)`** *(Green)* | Enqueue 1 **Mentah** orange (target `W1`, using independent `Size Mode`) |
| **`2`** or **`+ Set.Mat (2)`** *(Yellow)* | Enqueue 1 **Setengah Matang** orange (target `W2`, using independent `Size Mode`) |
| **`3`** or **`+ Matang (3)`** *(Orange)* | Enqueue 1 **Matang** orange (target `W3`, using independent `Size Mode`) |
| **`4`** or **`+ 3-Mix (4)`** | Enqueue **3-Mix** (1 Mentah + 1 Set.Matang + 1 Matang) |
| **`9`** or **`+ 9-Full (9)`** | Enqueue **ALL 9 Full Combinations** (`3 Maturities × 3 Independent Sizes [55/70/85 mm]`) |
| `15-Mix` / `30-Mix` *(Sorting Sim tab)* | Enqueue balanced reproducible seeded batch (`5/5/5` or `10/10/10`) with independent sizes |

## 2. Camera Navigation & CAD Inspection
| Mode | Action | Control |
| :--- | :--- | :--- |
| **Orbit Mode** *(Default)* | Rotate around target | Left Mouse Drag |
| **Orbit Mode** | Zoom in / out | Mouse Scroll Wheel |
| **Orbit Mode** | Pan target | Middle or Right Mouse Drag, or `W/A/S/D/Q/E` |
| **Free FPS Mode** | Move forward/back/left/right | `W / S / A / D` |
| **Free FPS Mode** | Move down / up | `Q / E` |
| **Free FPS Mode** | Look around | Right (or Left) Mouse Drag |
| **Both Modes** | Fast / Slow speed | Hold `Shift` (2.8×) / Hold `Ctrl` (0.25×) |
| **Both Modes** | Select 3D Component | Single Left-Click on any part (HiDPI-exact ray picking) |
| **Both Modes** | 2-Point Distance Ruler | Enable `2-Point Measure Mode` in `View & Cut`, then click 2 surfaces |
| **Global** | Capture PNG Screenshot | `F12` or `Shot(F12)` top bar button |
| **Global** | Exit Application | `Esc` |

> **Tip — Inspecting the EC-01 Chamber**: Use presets **`EC-01 Side HC-SR04`**, **`S1 Gate & Stopper`**, or **`Tunnel Interior`** (with `PVC Bore Cut (X=189)` + `Flip X` in `View & Cut`) to inspect the `+67.8°` PVC ultrasonic cutout, elevated 35° HC-SR04 beam, and golden `S-P09B` dual rounded stopper pins contacting the seated orange!

## 3. 16 Camera Presets
`Isometric`, `Front`, `Rear`, `Left`, `Right`, `Top`, `Bottom`, `Measurement Chamber`, `Servo S1 Close-Up`, `Servo S2 Close-Up`, `Ramp Close-Up`, `Electronics Close-Up`, `Sorting Bins`, **`EC-01 Side HC-SR04`**, **`S1 Gate & Stopper`**, **`Tunnel Interior`**.
