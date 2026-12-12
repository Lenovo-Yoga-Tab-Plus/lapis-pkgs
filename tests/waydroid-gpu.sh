#!/bin/bash
set -eu
source "$(dirname "$0")/../sm8650/lapis-utils/lapis-waydroid-gpu"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
gpu=$tmp/gpu
thermal=$tmp/thermal
profile=$tmp/profile
sensor=$thermal/thermal_zone17
mkdir -p "$gpu" "$sensor" "$tmp/bin"
export PATH="$tmp/bin:$PATH" STATE=FROZEN
cat >"$tmp/bin/lxc-info" <<'STUB'
#!/bin/bash
[[ $* == '-P /var/lib/waydroid/lxc -n waydroid -sH' ]] || exit 1
echo "$STATE"
STUB
chmod +x "$tmp/bin/lxc-info"
echo lapis-performance > "$profile"
echo quiet-therm > "$sensor/type"
echo enabled > "$sensor/mode"
echo 903000000 > "$gpu/max_freq"
echo 500000000 > "$gpu/min_freq"
check() {
    echo "$1" > "$sensor/temp"
    update_floor
    [[ $(<"$gpu/min_freq") == "$2" ]] || { echo "Expected $2 at $1, got $(<"$gpu/min_freq")"; exit 1; }
}
check 34000 500000000
STATE=RUNNING
check 34000 770000000
check 39999 770000000
# A temporary driver boost masks our floor across the thermal trip.
echo 903000000 > "$gpu/min_freq"
check 39999 903000000
check 40000 903000000
echo 770000000 > "$gpu/min_freq"
check 40000 500000000
check 38500 500000000
check 37999 770000000
STATE=FROZEN
check 35000 500000000
STATE=RUNNING
check 35000 770000000
echo 720000000 > "$gpu/max_freq"
echo 720000000 > "$gpu/min_freq"
check 35000 500000000
echo 903000000 > "$gpu/max_freq"
check 35000 770000000
check invalid 500000000
check 35000 770000000
echo disabled > "$sensor/mode"
check 35000 500000000
echo enabled > "$sensor/mode"
check 35000 770000000
echo lapis-balanced > "$profile"
echo 231000000 > "$gpu/min_freq"
check 35000 231000000
echo lapis-performance > "$profile"
echo 500000000 > "$gpu/min_freq"
check 35000 770000000
release_floor
[[ $(<"$gpu/min_freq") == 500000000 ]]
echo "Waydroid GPU tests passed"
