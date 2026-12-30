#!/bin/bash
# Exercise the hook with simulated NM, iw and kernel state only.
set -eu
hook="$(dirname "$0")/../sm8650/lapis-configs/lapis-wifi-suspend"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
# shellcheck source=/dev/null
source "$hook" test
pci=$work
mkdir -p "$pci/net/wlp1s0"
log() { :; }
modprobe() { echo "$*" >> "$work/actions"; }
ip() { echo "$*" >> "$work/actions"; }
iw() {
    case "$3" in
        info) echo "type ${mode-managed}" ;;
        link) echo "${link-Not connected.}" ;;
        *) exit 1 ;;
    esac
}
sleep() { if [[ $1 == 10 && ${join-no} == yes ]]; then state='100 (connected)'; fi; }
nmcli() {
    case "$*" in
        *'radio wifi') echo "${radio-enabled}" ;;
        *'device show wlp1s0') printf '%s\n%s\n' "${state-30 (disconnected)}" "${auto-yes}" ;;
        *'connection show') echo "802-11-wireless:${profile-yes}" ;;
        *'wifi rescan ifname wlp1s0') echo rescan >> "$work/actions" ;;
        *'wifi list ifname wlp1s0 --rescan no') echo "${freq-2447 MHz}" ;;
        *) exit 1 ;;
    esac
}
check() {
    : > "$work/actions"
    recover
    [[ $(cat "$work/actions") == "$1" ]] || { cat "$work/actions"; exit 1; }
}
radio=disabled check ''
auto=no check ''
profile=no check ''
state='100 (connected)' check ''
state='50 (configuring)' check ''
link='Connected to AP' check ''
mode=AP check ''
freq='' check rescan
freq=$'2447 MHz\n5220 MHz' check rescan
state='30 (disconnected)' join=yes check rescan
mkdir "$pci/net/p2p0"
check ''
rmdir "$pci/net/p2p0"
check $'rescan\nlink set wlp1s0 down\n-r ath12k_wifi7 ath12k\nath12k_wifi7'
echo "Wi-Fi resume checks passed"
