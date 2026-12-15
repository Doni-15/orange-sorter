#!/usr/bin/env bash
# Run only on a newly created temporary copy. No physical or cloud operations.
set -eu
root="$(git rev-parse --show-toplevel)"
out="$root/artifact/019-independent-final-qa/evidence"
final="$root/artifact/018-hardware-diagnostics-and-integration-prep/final"
qa_tmp="$(mktemp -d /tmp/orange-final-qa.XXXXXX)"
printf '%s\n' "$qa_tmp" > "$out/scratch-path.txt"
cp -a "$final/source/code_hardware" "$qa_tmp/"
mkdir -p "$qa_tmp/code_hardware/.pio" "$qa_tmp/pio-core" "$qa_tmp/artifact/018-hardware-diagnostics-and-integration-prep/evidence"
cp -a "$root/code_hardware/.pio/libdeps" "$qa_tmp/code_hardware/.pio/"
cp "$final/evidence/check-18r3-mutations.py" "$qa_tmp/artifact/018-hardware-diagnostics-and-integration-prep/evidence/"
for source in "$HOME/.platformio/platforms" "$HOME/.platformio/packages"; do
  mkdir "$qa_tmp/pio-core/${source##*/}"
  for package_dir in "$source"/*; do
    ln -s "$package_dir" "$qa_tmp/pio-core/${source##*/}/"
  done
done
export PLATFORMIO_CORE_DIR="$qa_tmp/pio-core" PLATFORMIO_SETTING_ENABLE_TELEMETRY=no PLATFORMIO_DISABLE_UPGRADE_CHECK=true
cd "$qa_tmp"
log() {
  local name="$1" limit="$2" rc=0
  shift 2
  {
    printf 'CWD=%s\nPLATFORMIO_CORE_DIR=%s\nCOMMAND=' "$PWD" "$PLATFORMIO_CORE_DIR"
    printf '%q ' timeout "$limit" "$@"
    printf '\n'
    timeout "$limit" "$@" || rc=$?
    printf '\nEXIT=%s\n' "$rc"
  } > "$out/$name.log" 2>&1
  printf '%s EXIT=%s\n' "$name" "$rc"
  return "$rc"
}
log suite-environment 20s pio --version || true
log native 500s env PLATFORMIO_BUILD_DIR="$qa_tmp/native-build" pio test -d code_hardware -e native &
log sanitizer 800s bash code_hardware/scripts/verify_native_sanitizers.sh &
log tooling-normal 90s python3 -u -B -m unittest discover -s code_hardware/scripts -p 'test_*.py' -v &
log tooling-optimized 90s python3 -O -u -B -m unittest discover -s code_hardware/scripts -p 'test_*.py' -v &
log mutation 600s python3 -u -B artifact/018-hardware-diagnostics-and-integration-prep/evidence/check-18r3-mutations.py &
(
  envs=(esp32doit-devkit-v1 hardware_diagnostics timing_10a timing_14_blynk smoke_01_esp32 smoke_02_i2c_scan smoke_03_tcs34725 smoke_04_hcsr04 smoke_05_oled smoke_06_servo_s1 smoke_07_servo_s2 smoke_08_integrated)
  args=()
  for environment in "${envs[@]}"; do args+=(-e "$environment"); done
  if log target-esp32 1400s pio run -d code_hardware -j 4 "${args[@]}"; then
    log xtensa 240s env GIT_DIR="$root/.git" GIT_WORK_TREE="$root" python3 -u -B code_hardware/scripts/check_xtensa_integrity.py --repo-root "$qa_tmp" --skip-archives || true
  fi
) &
wait
