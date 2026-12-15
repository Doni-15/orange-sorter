#!/usr/bin/env bash
set -euo pipefail

evidence=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
root=$(cd -- "$evidence/../../.." && pwd)
source_root=${1:-"$root/code_hardware"}
worker_source=${N02_WORKER_SOURCE:-"$source_root/src/cloud/Esp32NetworkWorker.cpp"}
work=${N02_WORK:-$(mktemp -d /tmp/orange-n02.XXXXXX)}
mkdir -p "$work"
mode=${N02_MODE:-plain}
flags=()
if [[ $mode == asan ]]; then
    flags=(-fsanitize=address,undefined -fno-omit-frame-pointer)
fi

python3 - "$worker_source" "$work" <<'PY'
from pathlib import Path
import sys

source = Path(sys.argv[1]).read_text()
out = Path(sys.argv[2])
start = source.index("struct Esp32BackendState {")
end = source.index("\n};", start) + len("\n};")
(out / "n02-worker-flags.inc").write_text(source[start:end] + "\n")
start = source.find("bool stopNtpTransport(")
if start == -1:
    start = source.index("bool backendNtpStart(")
end = source.index("bool backendBlynkConnect(", start)
(out / "n02-worker-functions.inc").write_text(source[start:end])
PY
set -x
"${CXX:-g++}" -std=c++17 -O1 -g -Wall -Wextra -Werror -Wno-unused-function "${flags[@]}" \
    -I"$work" -I"$source_root/include" -I"$source_root/test/native/support" "$evidence/n02-adapter-test.cpp" \
    "$source_root/src/cloud/NetworkWorkerBridge.cpp" "$source_root/src/cloud/NetworkTimeService.cpp" \
    -ffunction-sections -Wl,--gc-sections -o "$work/test"
"$work/test"
