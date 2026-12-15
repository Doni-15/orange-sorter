#!/usr/bin/env bash
set -eu
root="$(git rev-parse --show-toplevel)"
out="$root/artifact/019-independent-final-qa/evidence"
qa_tmp="$(cat "$out/scratch-path.txt")"
final="$root/artifact/018-hardware-diagnostics-and-integration-prep/final"
sdk="$HOME/.platformio/packages/framework-arduinoespressif32-esp32-libs"
xt="$HOME/.platformio/packages/toolchain-xtensa-esp-elf/bin/xtensa-esp32-elf"
esptool="$HOME/.platformio/packages/tool-esptool/esptool"
run() {
  printf 'COMMAND='
  printf '%q ' timeout 30s "$@"
  printf '\n'
  timeout 30s "$@"
  rc="$?"
  printf 'EXIT=%s\n' "$rc"
  return "$rc"
}
for env_name in esp32doit-devkit-v1 hardware_diagnostics timing_10a timing_14_blynk; do
  printf '\n%s\n' "$env_name"
  archived="$final/binaries/$env_name"
  built="$qa_tmp/code_hardware/.pio/build/$env_name"
  run sha256sum "$archived/firmware.bin" "$built/firmware.bin" "$archived/firmware.elf" "$built/firmware.elf"
  run stat -c '%s %n' "$archived/firmware.bin" "$built/firmware.bin"
  run "$esptool" --chip esp32 image-info "$archived/firmware.bin"
  run "$esptool" --chip esp32 image-info "$built/firmware.bin"
  run "$xt-size" "$archived/firmware.elf" "$built/firmware.elf"
  if [[ "$env_name" == esp32doit-devkit-v1 || "$env_name" == hardware_diagnostics ]]; then
    run "$xt-nm" -C -S --defined-only "$built/firmware.elf" | awk '/COMMAND=|gWorkerStack|xTaskCreateStaticPinnedToCore|EXIT=/'
  fi
done
built="$qa_tmp/code_hardware/.pio/build/esp32doit-devkit-v1"
run sha256sum "$built/bootloader.bin" "$built/partitions.bin" "$built/firmware.bin"
run python3 -B -c 'from pathlib import Path; import struct,sys; raw=Path(sys.argv[1]).read_bytes(); print(*[(n.split(b"\0",1)[0].decode(),hex(o),s) for m,t,u,o,s,n,f in struct.iter_unpack("<HBBII16sI", raw) if m==0x50aa],sep="\n")' "$built/partitions.bin"
run rg -n '^#define CONFIG_(ARDUINO_RUNNING_CORE|ARDUINO_LOOP_STACK_SIZE|ESP_INT_WDT($|_)|ESP_TASK_WDT_)' "$sdk/dio_qspi/include/sdkconfig.h"
