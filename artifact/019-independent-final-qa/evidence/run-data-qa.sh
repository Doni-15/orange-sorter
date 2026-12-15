#!/usr/bin/env bash
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../../.." && pwd)
hardware=${QA_SOURCE_ROOT:-"$root"}/code_hardware
fixture="$root/artifact/019-independent-final-qa/evidence/data-qa.cpp"
out=${QA_DATA_OUT:-$(mktemp -d /tmp/os-data-qa.XXXXXX)}
compiler=${CXX:-g++}
instrumentation=()
case ${1:-plain} in
    plain) ;;
    asan) instrumentation=(-fsanitize=address,undefined -fno-omit-frame-pointer) ;;
    tsan) instrumentation=(-fsanitize=thread -fno-omit-frame-pointer) ;;
    *) echo "Unknown build mode" >&2; exit 2 ;;
esac

sources=(
    "$hardware"/src/application/*.cpp
    "$hardware"/src/hardware/*.cpp
    "$hardware"/src/calibration/*.cpp
    "$hardware"/src/classification/*.cpp
    "$hardware"/src/cloud/CloudClient.cpp
    "$hardware"/src/cloud/NetworkTimeService.cpp
    "$hardware"/src/cloud/NetworkWorkerBridge.cpp
    "$hardware"/src/cloud/OfflineRecordQueue.cpp
)

mkdir -p "$out"
set -x
"$compiler" -std=c++17 -Wall -Wextra -Werror -O1 -g -pthread \
    -DORANGE_SORTER_NATIVE_CLASSIFICATION_TEST=1 -DORANGE_SORTER_NATIVE_FSM_TEST=1 \
    -I"$hardware/include" -I"$hardware/test/native/support" \
    "${instrumentation[@]}" "$fixture" "${sources[@]}" -o "$out/test-data"
"$out/test-data" "${2:-all}"
