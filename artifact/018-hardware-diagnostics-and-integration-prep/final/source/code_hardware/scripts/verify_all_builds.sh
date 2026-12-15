#!/usr/bin/env bash
# Builds the production firmware environment, all 8 isolated hardware smoke tests,
# and runs the host native data-model contract test.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
cd "${PROJECT_DIR}"

echo "========================================"
echo "1/3 Clean Build: Production Environment"
echo "========================================"
pio run -t clean -e esp32doit-devkit-v1
pio run -e esp32doit-devkit-v1

echo "========================================"
echo "2/3 Build: 8 Isolated Smoke Tests"
echo "========================================"
SMOKE_ENVS=(
    smoke_01_esp32
    smoke_02_i2c_scan
    smoke_03_tcs34725
    smoke_04_hcsr04
    smoke_05_oled
    smoke_06_servo_s1
    smoke_07_servo_s2
    smoke_08_integrated
)
for env_name in "${SMOKE_ENVS[@]}"; do
    echo "--- Building ${env_name} ---"
    pio run -e "${env_name}"
done

echo "========================================"
echo "3/3 Test: Host Native Contract Checks"
echo "========================================"
pio test -e native

echo "========================================"
echo "ALL BUILDS & NATIVE CHECKS PASSED"
echo "========================================"
