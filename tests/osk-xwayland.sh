#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
export HOME="$root" XDG_RUNTIME_DIR="$root/run" XDG_DATA_HOME="$root/data"
export XDG_CONFIG_HOME="$root/config" XDG_CACHE_HOME="$root/cache"
export GSETTINGS_BACKEND=keyfile LIBGL_ALWAYS_SOFTWARE=1
unset NO_AT_BRIDGE DISPLAY WAYLAND_DISPLAY DBUS_SESSION_BUS_ADDRESS SESSION_MANAGER XAUTHORITY GNOME_SHELL_SESSION_MODE
ext="$XDG_DATA_HOME/gnome-shell/extensions/osk@lapis"
mkdir -p "$ext" "$XDG_RUNTIME_DIR" "$XDG_CONFIG_HOME" "$XDG_CACHE_HOME"
cp -r sm8650/lapis-utils/lapis-osk/. "$ext/"
glib-compile-schemas --strict "$ext/schemas"
mv "$ext/extension.js" "$ext/subject.js"
cat > "$ext/extension.js" << 'JS'
import GLib from 'gi://GLib';
import Meta from 'gi://Meta';
import Clutter from 'gi://Clutter';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import LapisOSK from './subject.js';

export default class Test extends LapisOSK {
    enable() {
        super.enable();
        Main.overview.hide();
        console.log('OSKSTATE ready');
        let tick = 0;
        let device;
        GLib.timeout_add(0, 300, () => {
            const win = global.display.focus_window;
            if (win?.get_client_type() !== Meta.WindowClientType.X11 ||
                win.get_title() !== 'x11-entry')
                return GLib.SOURCE_CONTINUE;

            tick++;
            const kb = Main.keyboard._keyboard;
            if (tick <= 28 && kb?._keyboardVisible)
                console.error('OSKSTATE unexpected open');
            if ([18, 23, 28].includes(tick)) {
                const seat = global.stage.context.get_backend().get_default_seat();
                device ??= seat.create_virtual_device(Clutter.InputDeviceType.TOUCHSCREEN_DEVICE);
                const rect = win.get_frame_rect();
                const x = rect.x + Math.floor(rect.width / 2);
                const y = rect.y + Math.floor(rect.height * (tick === 18 ? 0.25 : 0.6));
                device.notify_touch_down(GLib.get_monotonic_time(), 0, x, y);
                if (tick === 23) {
                    GLib.timeout_add_once(0, 50, () =>
                        device.notify_touch_motion(GLib.get_monotonic_time(), 0, x + 60, y));
                }
                GLib.timeout_add_once(0, 120, () =>
                    device.notify_touch_up(GLib.get_monotonic_time(), 0));
            }
            if (tick === 33 && kb?._keyboardVisible)
                kb._keyboardController.commit('lapis').catch(logError);
            if (tick < 41)
                return GLib.SOURCE_CONTINUE;
            console.log('OSKSTATE closed=' + !kb?._keyboardVisible);
            return GLib.SOURCE_REMOVE;
        });
    }
}
JS

cat > "$root/entry.py" << 'PY'
import sys
import gi
gi.require_version('Gtk', '3.0')
from gi.repository import Gtk, GLib
win = Gtk.Window(title='x11-entry')
win.set_default_size(520, 180)
entry = Gtk.Entry()
box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
button = Gtk.Button(label="button")
button.set_focus_on_click(False)
box.pack_start(button,False,False,0)
box.pack_start(entry,True,True,0)
win.add(box)
win.show_all()
entry.grab_focus()

def dump():
    if entry.get_text() != 'lapis':
        return True
    open(sys.argv[1], 'w').write(entry.get_text())
    button.grab_focus()
    return False

GLib.timeout_add(200, dump)
Gtk.main()
PY

for registry in /usr/{lib,libexec}/at-spi2-registryd; do
    if [[ -x $registry ]]; then export REGISTRY=$registry; break; fi
done
dbus-run-session -- bash -c '
set -euo pipefail
gsettings set org.gnome.desktop.interface toolkit-accessibility false
gsettings set org.gnome.desktop.a11y.applications screen-keyboard-enabled false
gsettings set org.gnome.shell enabled-extensions "[\"osk@lapis\"]"
gsettings set org.gnome.shell disable-user-extensions false
gsettings set org.gnome.shell welcome-dialog-last-shown-version 99
"$REGISTRY" >"$HOME/reg.log" 2>&1 &
gnome-shell --wayland --headless --virtual-monitor 1280x800 >"$HOME/shell.log" 2>&1 &
pid=$!
for i in $(seq 1 60); do
  grep -q OSKSTATE "$HOME/shell.log" && break
  sleep 0.2
done
disp=$(sed -n "s/.*public X11 display \\(:[0-9]*\\).*/\\1/p" "$HOME/shell.log" | head -1)
auth=$(ls "$XDG_RUNTIME_DIR"/.mutter-Xwaylandauth.* 2>/dev/null | head -1)

test -n "$disp" && test -n "$auth"
XAUTHORITY="$auth" GTK_IM_MODULE=ibus GDK_BACKEND=x11 DISPLAY="$disp" \
  python3 "$HOME/entry.py" "$HOME/typed.txt" >"$HOME/x11.log" 2>&1 &
xapp=$!
for i in {1..160}; do
    grep -q "OSKSTATE closed=" "$HOME/shell.log" && break
    sleep 0.25
done
kill "$xapp" "$pid" 2>/dev/null || true
wait "$pid" || true
'
if ! grep -q 'OSKSTATE closed=true' "$root/shell.log" ||
   grep -Eq 'unexpected open|JS ERROR' "$root/shell.log" ||
   ! grep -qx lapis "$root/typed.txt"; then
    tail -50 "$root/shell.log" >&2
    cat "$root/x11.log" >&2
    exit 1
fi
echo 'XWayland OSK checks passed'
