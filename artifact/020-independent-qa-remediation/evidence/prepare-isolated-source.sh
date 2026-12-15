#!/usr/bin/env bash
# Create a clean working-source copy with local dependency binaries and cache isolation.
set -euo pipefail
repo="$(git rev-parse --show-toplevel)"
target="$(mktemp -d /tmp/orange-qa-020.XXXXXX)"
mkdir -p "$target/code_hardware/.pio" "$target/pio-core"
tar -C "$repo/code_hardware" --exclude='./.pio' --exclude=Secrets.hpp --exclude=__pycache__ -cf - . |
  tar -C "$target/code_hardware" -xf -
cp -a "$repo/code_hardware/.pio/libdeps" "$target/code_hardware/.pio/"
for category in platforms packages; do
  mkdir "$target/pio-core/$category"
  for dependency in "$HOME/.platformio/$category"/*; do
    ln -s "$dependency" "$target/pio-core/$category/"
  done
done
printf '%s\n' "$target"
