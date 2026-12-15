#!/usr/bin/env bash
set -euo pipefail
repo="$(git rev-parse --show-toplevel)"
qa="$repo/artifact/020-independent-qa-remediation/evidence"
target="$(bash "$qa/prepare-isolated-source.sh")"
printf '%s\n' "$target" > "$qa/package-a-target-path.txt"
export PLATFORMIO_CORE_DIR="$target/pio-core" PLATFORMIO_DISABLE_UPGRADE_CHECK=true PLATFORMIO_SETTING_ENABLE_TELEMETRY=no
cd "$target"
find code_hardware/include code_hardware/src code_hardware/scripts -type f -not -name Secrets.hpp -print0 |
  sort -z | xargs -0 sha256sum > "$qa/package-a-source.sha256"
rc=0
{
  printf 'CWD=%s\nCOMMAND=timeout 360s pio run -d code_hardware -j 4 -e esp32doit-devkit-v1 -e hardware_diagnostics -e timing_14_blynk\n' "$PWD"
  timeout 360s pio run -d code_hardware -j 4 -e esp32doit-devkit-v1 -e hardware_diagnostics -e timing_14_blynk || rc=$?
  printf '\nEXIT=%s\n' "$rc"
} > "$qa/package-a-target.log" 2>&1
exit "$rc"
