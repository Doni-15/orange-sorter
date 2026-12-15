Orange Sorter — Arduino IDE Build Instructions (OrangeSorter.ino)
==================================================================

1. Open this folder in Arduino IDE 2.x (folder name matches .ino filename).
2. Board: Tools -> Board -> esp32 -> DOIT ESP32 DEVKIT V1 (esp32doit-devkit-v1).
   Core baseline: espressif/arduino-esp32 3.x (PlatformIO espressif32@8.0.0).
3. Install every pinned library listed in LIBRARIES_REQUIRED.txt.
4. Serial Monitor baud rate: 115200 bps.
5. Credentials (optional for offline-only test):
   - Copy src/config/Secrets.hpp.example to src/config/Secrets.hpp locally.
   - Replace placeholder strings with your own WiFi & Blynk test credentials.
   - NEVER commit or submit src/config/Secrets.hpp inside the PAS ZIP archive.
6. Safety notice:
   - Production firmware boots strictly DISARMED (servo PWM pins held INPUT).
   - Interactive diagnostics (STD-DIAG-01) are intentionally excluded from this
     production bundle; use PlatformIO [env:hardware_diagnostics] for bench checks.
