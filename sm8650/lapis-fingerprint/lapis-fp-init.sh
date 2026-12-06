#!/bin/sh
# Initialize the real Goodix TA. The session is released at the end.
set -eu
root=${MINK_ROOT:-/opt/minkipc}
models=${MODEL_DIR:-$root/share/lapis-fp-models}
export LD_LIBRARY_PATH="$root/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
mode=${1:-init}
case "$mode" in
    init) count=14 ;;
    pre-enroll|challenge-session) count=15 ;;
    *) echo "usage: $0 [init|pre-enroll|challenge-session]" >&2; exit 2 ;;
esac
set -- --cmd 2:0x6d:256:KM --cmd 1:1000:560 --cmd 1:1001:344
for kind in asp palm; do
    for index in 0 1 2 3 4; do
        f=$models/$kind-$index.pkt
        test -r "$f" || { echo "Missing $f" >&2; exit 1; }
        set -- "$@" --cmd "1:1113:0x7d008:@$f"
    done
done
set -- "$@" --cmd 1:1005:100
if [ "$count" = 15 ]; then
    set -- "$@" --cmd 1:1006:104
fi
if [ "$mode" = challenge-session ]; then
    set -- "$@" --challenge-fd3
fi
if ! pgrep -x qtee_supplicant >/dev/null; then
    "$root/bin/qtee_supplicant" 3>&- >/dev/null 2>&1 &
    pid=$!
    trap 'kill "$pid" 2>/dev/null || :' EXIT
    sleep 1
    kill -0 "$pid"
fi
# Filter out raw key-service and shared-buffer dumps. Require every reply.
"$root/bin/gf_power" "$root/bin/gf_probe_model" goodixfp64 \
    /lib/firmware/goodixfp64.mbn --km-key --mem-size 0x401000 \
    "$@" |
awk -v expected="$count" '/^gf_probe: --- cmd/ {cmd=$5}
     /^gf_probe: ta status/ {print cmd, $NF; n++; if ($NF != "(0x0)") bad=1}
     /^gf_probe: ta ret / {r++; if ($NF != "(0x0)") bad=1}
     /^gf_probe: unload ret=0 / {unloaded=1}
     /^gf_probe: DONE ret=0$/ {done=1}
     /^gf_probe: pre-enroll challenge received( |$)/ {challenge=1}
     END {exit !(done && unloaded && !bad && n==expected && r==expected &&
                 (expected==14 || challenge))}' 3>&-
