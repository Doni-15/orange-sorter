#!/usr/bin/env bash
set -eu
base=code_hardware
scratch=$(mktemp -d /tmp/orange-s01-XXXXXX)
unity="${UNITY_SRC:-$base/.pio/libdeps/native/Unity/src}"
sanitizers=()
if [[ "${SANITIZE:-0}" == 1 ]]; then
    sanitizers=(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie)
fi
flags=(-DUNITY_INCLUDE_DOUBLE)
sources=("$base"/src/{application,calibration,classification,hardware}/*.cpp
         "$base"/src/cloud/{CloudClient,NetworkTimeService,NetworkWorkerBridge,OfflineRecordQueue}.cpp)
gcc -std=c99 "${flags[@]}" -I"$unity" -c "$unity/unity.c" -o "$scratch/unity.o"
timeout 45 g++ -std=c++17 -Wall -Wextra -Wshadow -Werror "${flags[@]}" "${sanitizers[@]}" \
    -I"$base/include" -I"$base/test/native/support" -I"$unity" \
    "$base/test/native/test_hardware_diagnostics/test_main.cpp" "${sources[@]}" \
    "${DIAG_SOURCE:-$base/src/diagnostics/HardwareDiagnostics.cpp}" "$scratch/unity.o" -o "$scratch/test"
ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 timeout 15 "$scratch/test"
