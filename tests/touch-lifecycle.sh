#!/usr/bin/env bash
# Exercise same-frame dismissal and Shell teardown on a private Wayland display.
set -euo pipefail
cd "$(dirname "$0")/.."
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
export HOME="$root" XDG_RUNTIME_DIR="$root/run" XDG_DATA_HOME="$root/data"
export XDG_CONFIG_HOME="$root/config" XDG_CACHE_HOME="$root/cache"
export GSETTINGS_BACKEND=keyfile LIBGL_ALWAYS_SOFTWARE=1 GTK_A11Y=none
unset DISPLAY WAYLAND_DISPLAY DBUS_SESSION_BUS_ADDRESS SESSION_MANAGER XAUTHORITY GNOME_SHELL_SESSION_MODE
ext="$XDG_DATA_HOME/gnome-shell/extensions/touch@lapis"
mkdir -p "$ext" "$XDG_RUNTIME_DIR"
cp -r sm8650/lapis-utils/lapis-touch/. "$ext/"
glib-compile-schemas --strict "$ext/schemas"
mv "$ext/extension.js" "$ext/subject.js"
cat >"$ext/extension.js" <<'JS'
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import LapisTouch from './subject.js';

const wait = ms => new Promise(resolve => GLib.timeout_add(GLib.PRIORITY_DEFAULT, ms, () => {
    resolve();
    return GLib.SOURCE_REMOVE;
}));

export default class Test extends LapisTouch {
    enable() {
        super.enable();
        this.exercise().catch(error => console.error('LIFECYCLE failed', error));
    }

    async exercise() {
        this._settings.set_int('hide-mode', 0);
        this._settings.set_boolean('badges', true);
        await wait(1500);
        Main.overview.hide();
        await wait(800);
        const frame = this._frame;
        this._settings.set_boolean('wallpaper-color', true);
        for (const radius of [42, 0, 12, 0, 28]) {
            this._settings.set_int('blur-radius', radius);
            await wait(100);
            const effect = this._backdrop.get_effect('lt-blur');
            if (frame !== this._frame || this._backdrop.visible !== !!radius ||
                !!effect !== !!radius || (!radius && (this._tint.opacity !== 0 || frame.style.includes('transparent'))))
                throw new Error('Incorrect backdrop state at radius ' + radius);
        }
        const access = new Gio.Settings({schema_id: 'org.gnome.desktop.a11y.applications'});
        access.set_boolean('screen-keyboard-enabled', true);
        for (let i = 0; i < 30 && !Main.keyboard.keyboardActor; i++)
            await wait(100);
        this._run('keyboard');
        for (let i = 0; i < 30 && !Main.keyboard.visible; i++)
            await wait(100);
        await wait(500);
        const kb = Main.keyboard.keyboardActor;
        if (!Main.keyboard.visible || !frame.visible || this._strut.y !== frame.y ||
            Math.abs(kb.get_transformed_position()[1] + kb.height - frame.y) > 1)
            throw new Error('Keyboard and taskbar edges do not line up');
        this._run('keyboard');
        await wait(700);
        if (Main.keyboard.visible || !frame.visible)
            throw new Error('Keyboard toggle failed');
        access.set_boolean('screen-keyboard-enabled', false);
        for (const id of ['floating', 'touchpad', 'levels']) {
            for (let i = 0; i < 5; i++) {
                this._panel(id);
                this._closePanel();
                if (this._pad || this._panelLater)
                    throw new Error(id + ' left a pending panel');
                await wait(80);
            }
            this._panel(id);
            for (let i = 0; i < 30 && !this._pad?.mapped; i++)
                await wait(100);
            if (!this._pad?.mapped)
                throw new Error(id + ' did not appear');
            this._closePanel();
        }
        await wait(300);
        console.log('LIFECYCLE completed');
    }
}
JS
dbus-run-session -- bash -se <<'SESSION'
gsettings set org.gnome.shell enabled-extensions "['touch@lapis']"
gsettings set org.gnome.shell disable-user-extensions false
gsettings set org.gnome.shell welcome-dialog-last-shown-version '99'
gnome-shell --wayland --headless --virtual-monitor 1280x800 --no-x11 >"$HOME/shell.log" 2>&1 &
pid=$!
for i in {1..60}; do
    grep -q 'LIFECYCLE' "$HOME/shell.log" && break
    kill -0 "$pid" || break
    sleep 1
done
# Leave the extension enabled to exercise Shell's actual destruction order.
kill -TERM "$pid" 2>/dev/null || true
wait "$pid" || true
SESSION
log="$root/shell.log"
if ! grep -q 'LIFECYCLE completed' "$log" ||
   ! grep -q 'Shutting down GNOME Shell' "$log" ||
   grep -Eq 'LIFECYCLE failed|JS ERROR|CRITICAL|already disposed|Spurious clutter_actor_allocate' "$log"; then
    tail -80 "$log" >&2
    exit 1
fi
echo 'Lapis Touch panel and shutdown checks passed'
