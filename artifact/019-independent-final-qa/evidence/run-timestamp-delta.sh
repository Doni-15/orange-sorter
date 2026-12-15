#!/usr/bin/env bash
set -eu
root="$(git rev-parse --show-toplevel)"
out="$root/artifact/019-independent-final-qa/evidence"
qa_tmp="$(cat "$out/scratch-path.txt")"
case "$qa_tmp" in /tmp/orange-final-qa.*) ;; *) exit 2 ;; esac
cd "$qa_tmp"
export PLATFORMIO_CORE_DIR="$qa_tmp/pio-core" PLATFORMIO_BUILD_DIR="$qa_tmp/diag-timestamp"
export PLATFORMIO_DISABLE_UPGRADE_CHECK=true PLATFORMIO_SETTING_ENABLE_TELEMETRY=no
export PLATFORMIO_BUILD_FLAGS="-fmacro-prefix-map=$qa_tmp/pio-core/packages=$HOME/.platformio/packages"
export SOURCE_DATE_EPOCH="$(date -u -d '2026-12-14 09:38:08' +%s)"
rc=0
{
  printf 'CWD=%s\nSOURCE_DATE_EPOCH=%s\nCOMMAND=timeout 300s pio run -d code_hardware -j 4 -e hardware_diagnostics\n' "$PWD" "$SOURCE_DATE_EPOCH"
  timeout 300s pio run -d code_hardware -j 4 -e hardware_diagnostics || rc=$?
  printf '\nEXIT=%s\n' "$rc"
} > "$out/rebuild-diag-timestamp.log" 2>&1
if [ "$rc" -ne 0 ]; then exit "$rc"; fi
{
  printf 'COMMAND=timeout 25s python3 -B audit-timestamp-delta.py ARCHIVE MACRO_REMAP_BUILD TIMESTAMP_REMAP_BUILD\n'
  timeout 25s python3 -B "$out/audit-timestamp-delta.py" "$root/artifact/018-hardware-diagnostics-and-integration-prep/final/binaries" "$qa_tmp/rebuild-original-package-path" "$PLATFORMIO_BUILD_DIR" || rc=$?
  printf '\nEXIT=%s\n' "$rc"
} > "$out/timestamp-delta.log" 2>&1
exit "$rc"
