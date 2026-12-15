#!/usr/bin/env bash
set -euo pipefail
repo="$(git rev-parse --show-toplevel)"
qa="$repo/artifact/020-independent-qa-remediation/evidence"
target="$(bash "$qa/prepare-isolated-source.sh")"
export PLATFORMIO_CORE_DIR="$target/pio-core" PLATFORMIO_DISABLE_UPGRADE_CHECK=true PLATFORMIO_SETTING_ENABLE_TELEMETRY=no
python3 -B - "$target/code_hardware/src/cloud/Esp32NetworkWorker.cpp" <<'PY'
from pathlib import Path
import sys
path = Path(sys.argv[1])
text = path.read_text()
before = "        sizeof(gWorkerStack),"
assert text.count(before) == 1
path.write_text(text.replace(before, "        1536u,"))
PY
cd "$target"
printf 'MUTANT: retain 6144-byte aligned array but pass 1536 bytes to task creation.\n'
printf 'CWD=%s\nCOMMAND=timeout 150s pio run -d code_hardware -j 4 -e esp32doit-devkit-v1\n' "$PWD"
sha256sum code_hardware/src/cloud/Esp32NetworkWorker.cpp
timeout 150s pio run -d code_hardware -j 4 -e esp32doit-devkit-v1
printf 'COMPILE_EXIT=0\n'
rc=0
xt="$HOME/.platformio/packages/toolchain-xtensa-esp-elf/bin/xtensa-esp32-elf"
printf 'COMMAND=timeout 30s python3 -B n01-elf-oracle.py XTENSA MUTANT.ELF\n'
timeout 30s python3 -B "$qa/n01-elf-oracle.py" "$xt" "$target/code_hardware/.pio/build/esp32doit-devkit-v1/firmware.elf" || rc=$?
printf 'ORACLE_EXIT=%s\n' "$rc"
test "$rc" -eq 1
