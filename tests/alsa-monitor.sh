#!/usr/bin/env bash
# Exercise the monitor in a temporary tree without touching the host policy.
set -euo pipefail
cd "$(dirname "$0")/.."
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
export LAPIS_ALSA_SRC="$root/source.lua" LAPIS_ALSA_DST="$root/local/alsa.lua"
helper=sm8650/lapis-sound-conf/lapis-patch-alsa-monitor
cp "${1:-/usr/share/wireplumber/scripts/monitors/alsa.lua}" "$LAPIS_ALSA_SRC"
"$helper"
luac -p "$LAPIS_ALSA_DST"
grep -q 'local names = id_name_table\[id\]' "$LAPIS_ALSA_DST"
! grep -q 'id_name_table\[parent_id\]' "$LAPIS_ALSA_DST"
cp "$LAPIS_ALSA_DST" "$root/generated"
"$helper"
cmp "$root/generated" "$LAPIS_ALSA_DST"
"$helper" --remove
test ! -e "$LAPIS_ALSA_DST"
"$helper"
echo '-- local edit' >>"$LAPIS_ALSA_DST"
cp "$LAPIS_ALSA_DST" "$root/edited"
if "$helper" || "$helper" --remove; then exit 1; fi
cmp "$root/edited" "$LAPIS_ALSA_DST"
cp "$root/generated" "$LAPIS_ALSA_DST"
echo '-- changed upstream' > "$LAPIS_ALSA_SRC"
"$helper"
test ! -e "$LAPIS_ALSA_DST"
ln -s "$LAPIS_ALSA_SRC" "$LAPIS_ALSA_DST"
if "$helper"; then exit 1; fi
test -L "$LAPIS_ALSA_DST"
echo 'ALSA monitor tests passed'
