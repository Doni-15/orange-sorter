#!/usr/bin/env bash
set -euo pipefail
repo="$(git rev-parse --show-toplevel)"
qa="$repo/artifact/020-independent-qa-remediation/evidence"
original="$repo/artifact/019-independent-final-qa/evidence/safety-motion.cpp"
scratch="$(bash "$qa/prepare-isolated-source.sh")"
cd "$scratch"
sha256sum "$original" code_hardware/{src/main.cpp,include/application/OrangeSorter.hpp,src/application/{OrangeSorter,ProductionApplication,FaultSupervisor,CooperativeAcquisition,UltrasonicSampler}.cpp}
sources=(code_hardware/src/{application,calibration,classification,hardware}/*.cpp
         code_hardware/src/cloud/{CloudClient,NetworkTimeService,NetworkWorkerBridge,OfflineRecordQueue}.cpp)
set -x
timeout 75s g++ -std=c++17 -Wall -Wextra -Werror -Wshadow -DORANGE_SORTER_NATIVE_FSM_TEST \
  -Icode_hardware/include -Icode_hardware/test/native/support "$original" "${sources[@]}" -o "$scratch/motion"
status=0
timeout 20s "$scratch/motion" || status=$?
set +x
printf 'EXIT=%s\n' "$status"
exit "$status"
