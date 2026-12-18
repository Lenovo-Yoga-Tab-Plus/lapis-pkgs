#!/usr/bin/env bash
set -euo pipefail
test_dir=$(realpath "$(dirname "$0")")
cd "${1:?pass a patched PipeWire tree with a Meson build directory}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
pulse=src/modules/module-protocol-pulse
cc -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -Ibuild -Ibuild/src -Isrc -Isrc/modules -I"$pulse" -Ispa/include -Ibuild/spa/include \
    "$test_dir/pulse-card.c" "$pulse/collect.c" -Lbuild/src/pipewire \
    -Wl,-rpath,"$PWD/build/src/pipewire" -lpipewire-0.3 -o "$tmp/test"
"$tmp/test"
