# Build & Installation Guide (Arch Linux)

## 1. Prerequisites
Install required system packages on Arch Linux:
```bash
sudo pacman -S --needed base-devel cmake ninja git glfw glew glm mesa
```
CMake automatically fetches `Dear ImGui v1.91.8`, `nlohmann/json v3.11.3`, and `stb_image_write.h` into `build/_deps/` during configure.

## 2. Configure & Build
```bash
cd simulasi_opengl
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

## 3. Run Automated Engineering QA Tests
```bash
ctest --test-dir build --output-on-failure
```

## 4. Launch Interactive 3D Simulator
```bash
./build/orange_sorter_sim
```
Optional CLI flags:
- `--root <path>`: Override path containing `config/` and `assets/` (defaults to compile-time `SIM_PROJECT_ROOT`).
- `--capture-shots <dir>`: Automatically render and save 7 engineering QA PNG views (`01_isometric_cad_ui.png` .. `07_electronics_tray_closeup.png`).
