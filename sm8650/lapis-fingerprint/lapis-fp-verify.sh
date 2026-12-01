#!/bin/sh
# Drive real, event-based fingerprint authentication through the Goodix TA.
#
# Exit codes from gf_probe --wait-auth:
#   0  - TEE reported AUTH_MATCH (status=0, type=1, fid!=0)
#   10 - TEE reported AUTH_NO_MATCH (GF_ERROR_NOT_MATCH = 1006 / 1119)
#   7  - Cancelled via SIGTERM/SIGINT
#   6  - Timeout waiting for a finger scan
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

gid=${LAPIS_GID:-1000}
opid=${LAPIS_OPID:-0}
seconds=${LAPIS_IRQ_SECONDS:-30}

set -- --cmd 2:0x6d:256:KM --cmd 1:1000:560 --cmd 1:1001:344
for kind in asp palm; do
    for index in 0 1 2 3 4; do
        f=$models/$kind-$index.pkt
        test -r "$f" || { echo "Missing $f" >&2; exit 1; }
        set -- "$@" --cmd "1:1113:0x7d008:@$f"
    done
done
set -- "$@" --cmd 1:1005:100 --cmd 1:1014:100:GROUP --cmd 1:1015:180 --cmd 1:1010:120:AUTH

if ! pgrep -x qtee_supplicant >/dev/null; then
    "$root/bin/qtee_supplicant" 3>&- >/dev/null 2>&1 &
    sleep 1
fi

exec "$root/bin/gf_probe" goodixfp64 \
    "$fw" --km-key --mem-size 0x401000 \
    --gid "$gid" --opid "$opid" \
    "$@" --irq "$seconds" --wait-auth
