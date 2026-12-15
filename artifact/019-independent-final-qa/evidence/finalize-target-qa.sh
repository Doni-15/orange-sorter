#!/usr/bin/env bash
set -eu
root="$(git rev-parse --show-toplevel)"
out="$root/artifact/019-independent-final-qa/evidence"
qa_tmp="$(cat "$out/scratch-path.txt")"
case "$qa_tmp" in /tmp/orange-final-qa.*) ;; *) exit 2 ;; esac
cd "$qa_tmp"
export PLATFORMIO_CORE_DIR="$qa_tmp/pio-core" PLATFORMIO_SETTING_ENABLE_TELEMETRY=no PLATFORMIO_DISABLE_UPGRADE_CHECK=true
log() {
  local name="$1" limit="$2" rc=0
  shift 2
  {
    printf 'CWD=%s\nPLATFORMIO_DISABLE_UPGRADE_CHECK=%s\nCOMMAND=' "$PWD" "$PLATFORMIO_DISABLE_UPGRADE_CHECK"
    printf '%q ' timeout "$limit" "$@"
    printf '\n'
    timeout "$limit" "$@" || rc=$?
    printf '\nEXIT=%s\n' "$rc"
  } > "$out/$name.log" 2>&1
  printf '%s EXIT=%s\n' "$name" "$rc"
  return "$rc"
}
targets=(esp32doit-devkit-v1 hardware_diagnostics timing_10a timing_14_blynk smoke_01_esp32 smoke_02_i2c_scan smoke_03_tcs34725 smoke_04_hcsr04 smoke_05_oled smoke_06_servo_s1 smoke_07_servo_s2 smoke_08_integrated)
args=()
for environment in "${targets[@]}"; do args+=(-e "$environment"); done
log target-esp32-offline 400s pio run -d code_hardware -j 4 "${args[@]}"
log xtensa 240s env GIT_DIR="$root/.git" GIT_WORK_TREE="$root" python3 -u -B code_hardware/scripts/check_xtensa_integrity.py --repo-root "$qa_tmp" --skip-archives
log arduino-link-offline 180s pio run -d "$qa_tmp/arduino-project" -j 3
log arduino-export-equality 15s cmp "$qa_tmp/arduino-project/OrangeSorter/EXPORT_SHA256SUMS.txt" "$root/artifact/018-hardware-diagnostics-and-integration-prep/final/arduino-ino/OrangeSorter/EXPORT_SHA256SUMS.txt"
