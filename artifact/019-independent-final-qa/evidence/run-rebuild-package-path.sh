#!/usr/bin/env bash
set -eu
root="$(git rev-parse --show-toplevel)"
out="$root/artifact/019-independent-final-qa/evidence"
qa_tmp="$(cat "$out/scratch-path.txt")"
case "$qa_tmp" in /tmp/orange-final-qa.*) ;; *) exit 2 ;; esac
cd "$qa_tmp"
export PLATFORMIO_CORE_DIR="$qa_tmp/pio-core"
export PLATFORMIO_BUILD_FLAGS="-fmacro-prefix-map=$qa_tmp/pio-core/packages=$HOME/.platformio/packages"
export PLATFORMIO_BUILD_DIR="$qa_tmp/rebuild-original-package-path" PLATFORMIO_DISABLE_UPGRADE_CHECK=true PLATFORMIO_SETTING_ENABLE_TELEMETRY=no
rc=0
{
  printf 'CWD=%s\nPLATFORMIO_BUILD_FLAGS=%s\nPLATFORMIO_BUILD_DIR=%s\n' "$PWD" "$PLATFORMIO_BUILD_FLAGS" "$PLATFORMIO_BUILD_DIR"
  printf 'COMMAND=timeout 530s pio run -d code_hardware -j 4 -e esp32doit-devkit-v1 -e hardware_diagnostics -e timing_10a -e timing_14_blynk\n'
  timeout 530s pio run -d code_hardware -j 4 -e esp32doit-devkit-v1 -e hardware_diagnostics -e timing_10a -e timing_14_blynk || rc=$?
  printf '\nEXIT=%s\n' "$rc"
} > "$out/rebuild-package-path.log" 2>&1
if [ "$rc" -ne 0 ]; then exit "$rc"; fi
{
  printf 'COMMAND=timeout 30s python3 -B audit-binary-delta.py ARCHIVE ISOLATED_BUILD INSTALLED_PACKAGE_PATH_BUILD\n'
  timeout 30s python3 -B "$out/audit-binary-delta.py" "$root/artifact/018-hardware-diagnostics-and-integration-prep/final/binaries" "$qa_tmp/code_hardware/.pio/build" "$PLATFORMIO_BUILD_DIR" || rc=$?
  printf '\nEXIT=%s\n' "$rc"
} > "$out/binary-delta.log" 2>&1
exit "$rc"
