#!/bin/sh
# Drive real, event-based fingerprint enrollment through the Goodix TA and
# persist the template via command 1012 (save) once remaining touches == 0.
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

if [ -z "${GK_STATE:-}" ]; then
    if [ -d /var/lib/lapis-fingerprint ]; then
        gk_state=/var/lib/lapis-fingerprint/gk-state
    elif [ -f /var/lib/fprint/lapis-gk-test-handle ]; then
        gk_state=/var/lib/fprint/lapis-gk-test-handle
    else
        mkdir -p -m 0700 /var/lib/lapis-fingerprint
        gk_state=/var/lib/lapis-fingerprint/gk-state
    fi
else
    gk_state=$GK_STATE
fi
gid=${LAPIS_GID:-1000}
seconds=${LAPIS_IRQ_SECONDS:-120}

set -- --cmd 2:0x6d:256:KM --cmd 1:1000:560 --cmd 1:1001:344
for kind in asp palm; do
    for index in 0 1 2 3 4; do
        f=$models/$kind-$index.pkt
        test -r "$f" || { echo "Missing $f" >&2; exit 1; }
        set -- "$@" --cmd "1:1113:0x7d008:@$f"
    done
done
set -- "$@" --cmd 1:1005:100 --cmd 1:1014:100:GROUP --cmd 1:1006:104 --cmd 1:1007:176:HAT

if [ -n "${GK_PIN:-}" ]; then
    set -- --gk-state "$gk_state" --gk-pin "$GK_PIN" "$@"
else
    set -- --gk-state "$gk_state" --gk-auto "$@"
fi

if [ -x "$root/bin/lapis-gk-state" ]; then
    "$root/bin/lapis-gk-state" || true
fi

if ! pgrep -x qtee_supplicant >/dev/null; then
    "$root/bin/qtee_supplicant" 3>&- >/dev/null 2>&1 &
    sleep 1
fi

probe_pid=
stop_probe() {
    if [ -z "$probe_pid" ]; then
        return
    fi
    pid=$probe_pid
    probe_pid=
    kill -TERM "$pid" 2>/dev/null || true
    wait "$pid" 2>/dev/null || true
}
on_cancel() {
    trap - TERM INT
    stop_probe
    if [ -x "$root/bin/lapis-gk-state" ]; then
        "$root/bin/lapis-gk-state" || true
    fi
    exit 143
}
trap on_cancel TERM INT

set +e
"$root/bin/gf_probe" goodixfp64 \
    "$fw" --km-key --mem-size 0x401000 \
    --gid "$gid" "$@" --irq "$seconds" --auto-save &
probe_pid=$!
wait "$probe_pid"
rc=$?
probe_pid=
trap - TERM INT
set -e
if [ -x "$root/bin/lapis-gk-state" ]; then
    "$root/bin/lapis-gk-state" || true
fi
exit "$rc"
