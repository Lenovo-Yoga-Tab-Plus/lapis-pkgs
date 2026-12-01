#!/bin/sh
# Enumerate templates stored in the Goodix TA for group $LAPIS_GID (cmd 1015).
set -eu
if [ -z "${MINK_ROOT:-}" ]; then
    if [ -d /usr/lib/lapis-fingerprint ]; then
        root=/usr/lib/lapis-fingerprint
    else
        root=/opt/minkipc
    fi
else
    root=$MINK_ROOT
fi
models=${MODEL_DIR:-$root/share/lapis-fp-models}
if [ -f "$root/share/goodixfp64.mbn" ]; then
    fw=$root/share/goodixfp64.mbn
else
    fw=/lib/firmware/goodixfp64.mbn
fi
export LD_LIBRARY_PATH="$root/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

gid=${1:-${LAPIS_GID:-1000}}

set -- --cmd 2:0x6d:256:KM --cmd 1:1000:560 --cmd 1:1001:344
for kind in asp palm; do
    for index in 0 1 2 3 4; do
        f=$models/$kind-$index.pkt
        test -r "$f" || { echo "Missing $f" >&2; exit 1; }
        set -- "$@" --cmd "1:1113:0x7d008:@$f"
    done
done
set -- "$@" --cmd 1:1005:100 --cmd 1:1014:100:GROUP --cmd 1:1015:180

if ! pgrep -x qtee_supplicant >/dev/null; then
    "$root/bin/qtee_supplicant" 3>&- >/dev/null 2>&1 &
    sleep 1
fi

exec "$root/bin/gf_power" "$root/bin/gf_probe" goodixfp64 \
    "$fw" --km-key --mem-size 0x401000 \
    --gid "$gid" "$@"
