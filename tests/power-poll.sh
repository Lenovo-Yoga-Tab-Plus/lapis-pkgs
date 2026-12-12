#!/usr/bin/env bash
# Exercise GNOME's polling logic with actual GIO async reads and no live shell.
set -euo pipefail
cd "$(dirname "$0")/../sm8650/lapis-utils"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd_path=$PWD
cd "$tmp"
printf '75\n' > charge_control_start_threshold
printf '80\n' > charge_control_end_threshold
printf '1\n' > cabc_mode
{
    echo "import Gio from 'gi://Gio';"
    echo "const BATTERY = '.';"
    sed -n '/^function readText/,/^}/p' "$cd_path/power-extension.js"
    echo 'class Indicator {'
    sed -n '/^    async _sync()/,/^    }$/p' "$cd_path/power-extension.js"
    cat <<'JS'
}
const p = new Indicator();
p._conservation = {};
p._cabc = {};
p._cabcPath = './cabc_mode';
const first = p._sync();
const pending = p._poll;
if (!pending || p._conservation.checked !== undefined)
    throw Error('Poll did not yield');
const duplicate = p._sync();
if (pending !== p._poll)
    throw Error('Overlapping polls');
await Promise.all([first, duplicate]);
if (!p._cabc.checked || !p._conservation.checked || p._poll)
    throw Error('Initial read failed');
p._cabcPath = './missing';
p._conservation.checked = false;
const stale = p._sync();
p._poll.cancel();
await stale;
if (p._conservation.checked || p._poll)
    throw Error('Cancelled poll updated the indicator');
await p._sync();
if (!p._conservation.checked || !p._cabc.checked)
    throw Error('Missing CABC affected battery state');
JS
} > test.js
gjs -m test.js
