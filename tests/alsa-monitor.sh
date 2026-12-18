#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
file=src/scripts/monitors/alsa.lua
mkdir -p "$root/${file%/*}"
cp "${1:-/usr/share/wireplumber/scripts/monitors/alsa.lua}" "$root/$file"
patch -s -d "$root" -p1 <sm8650/lapis-sound-conf/alsa-device-ownership.patch
luac -p "$root/$file"
lua tests/alsa-monitor.lua "$root/$file"
