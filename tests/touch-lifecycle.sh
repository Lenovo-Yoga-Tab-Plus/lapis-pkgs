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
mkdir -p "$XDG_DATA_HOME/applications"
cat >"$XDG_DATA_HOME/applications/page.lapis.Test.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=Lapis Test
Exec=gjs
Icon=utilities-terminal
EOF
cat >"$HOME/client.js" <<'JS'
import Gtk from 'gi://Gtk?version=4.0';
const app = new Gtk.Application({application_id: 'page.lapis.Test'});
app.connect('activate', () => {
    const window = new Gtk.ApplicationWindow({application: app, title: 'Lapis Test',
        default_width: 420, default_height: 300});
    window.present();
});
app.run([]);
JS
cat >"$ext/extension.js" <<'JS'
import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {QuickSlider, QuickToggle} from 'resource:///org/gnome/shell/ui/quickSettings.js';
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

    async checkQuickSettings() {
        const menu = Main.panel.statusArea.quickSettings.menu;
        const grid = menu._grid;
        const layout = grid.layout_manager;
        const columns = layout.nColumns;
        const span = item => layout.get_child_meta(grid, item).columnSpan;
        const first = new QuickToggle({title: 'Duplicate'});
        const second = new QuickToggle({title: 'Duplicate'});
        const unavailable = new QuickToggle({title: 'Unavailable', visible: false});
        const slider = new QuickSlider();
        for (const item of [first, second, unavailable])
            menu.addItem(item);
        menu.addItem(slider, 2);
        const original = [...grid];
        await wait(200);
        const id = item => this._quick._records.get(item).id;
        if (!id(first) || id(first) === id(second) || unavailable.visible)
            throw new Error('Tile identity or native visibility changed');
        first.icon_name = 'starred-symbolic';
        this._settings.set_strv('qs-hidden', ['starred-symbolic|Duplicate']);
        if (this._settings.get_strv('qs-hidden')[0] !== id(first))
            throw new Error('Legacy hidden tile was not migrated');
        this._settings.set_strv('qs-order', [id(second), id(first)]);
        first.title = 'Changed';
        first.show();
        for (const count of [3, 4, 5, 6]) {
            this._settings.set_int('qs-columns', count);
            menu.open(false);
            await wait(200);
            if (!grid.mapped || grid.width <= 0 || layout.nColumns !== count || span(slider) !== count ||
                first.visible || unavailable.visible || [...grid].indexOf(first) < [...grid].indexOf(second))
                throw new Error('Incorrect Quick Settings layout at ' + count);
            menu.close(false);
        }
        this._settings.set_boolean('qs-sliders-full', false);
        if (span(slider) !== 2)
            throw new Error('Slider did not regain its original span');
        this._quick.restore();
        if (!first.visible || unavailable.visible || layout.nColumns !== columns ||
            span(slider) !== 2 || original.some((item, i) => item !== grid.get_child_at_index(i)))
            throw new Error('Native Quick Settings layout was not restored');
        for (const key of ['qs-columns', 'qs-sliders-full', 'qs-order', 'qs-hidden'])
            this._settings.reset(key);
        this._quick.attach();
        for (const item of [first, second, unavailable, slider])
            item.destroy();
        await wait(200);
        if (this._settings.get_strv('qs-known').some(line => line.includes('Duplicate')))
            throw new Error('Removed tile remained in preferences');
    }

    async checkGrip() {
        const touch = this.testTouch ??= global.stage.context.get_backend().get_default_seat()
            .create_virtual_device(Clutter.InputDeviceType.TOUCHSCREEN_DEVICE);
        const monitor = Main.layoutManager.primaryMonitor;
        for (const mode of [1, 0]) {
            this._settings.set_int('hide-mode', mode);
            if (mode === 1) {
                this._stopHide();
                this._setCollapsed(true);
            } else {
                // Simulate entering fullscreen with Always visible selected.
                Object.defineProperty(monitor, 'inFullscreen', {value: true, configurable: true});
                this._position();
                if (!this._text.button.mapped)
                    throw new Error('Floating button missing in fullscreen');
            }
            await wait(350);
            const bounds = this._revealBounds;
            if (!this._collapsed || this._frame.visible || this._reserved !== 0 || !bounds)
                throw new Error('Bad collapsed edge state in mode ' + mode);
            const start = this._side.local(bounds);
            const x = start.x + start.width / 2;
            const y = start.y + start.height - 8;
            // Plain tap at the edge must pass through instead of revealing.
            touch.notify_touch_down(GLib.get_monotonic_time(), 0, x, y);
            await wait(60);
            touch.notify_touch_up(GLib.get_monotonic_time(), 0);
            await wait(200);
            if (this._frame.visible || !this._collapsed)
                throw new Error('Edge tap revealed taskbar in mode ' + mode);
            // Inward swipe from the edge reveals the taskbar.
            touch.notify_touch_down(GLib.get_monotonic_time(), 0, x, y);
            await wait(60);
            touch.notify_touch_motion(GLib.get_monotonic_time(), 0, x, y - 60);
            await wait(60);
            touch.notify_touch_up(GLib.get_monotonic_time(), 0);
            await wait(350);
            if (!this._frame.visible || this._collapsed || this._reserved !== this._edge.height)
                throw new Error('Edge swipe failed to reveal taskbar in mode ' + mode);
        }
        delete monitor.inFullscreen;
        this._position();
        if (this._revealBounds || !this._frame.visible)
            throw new Error('Always visible retained edge reveal bounds');
        // No window overlaps the dock on this empty desktop.
        this._settings.set_int('hide-mode', 2);
        this._setCollapsed(true);
        await wait(600);
        if (!this._frame.visible || this._collapsed)
            throw new Error('Intellihide failed to reopen on an empty workspace');
        this._settings.set_int('hide-mode', 0);
    }

    async checkTextActions() {
        const tool = this._text;
        const touch = this.testTouch ??= global.stage.context.get_backend().get_default_seat()
            .create_virtual_device(Clutter.InputDeviceType.TOUCHSCREEN_DEVICE);
        const tap = async (actor, move = 0) => {
            const [left, top] = actor.get_transformed_position();
            const x = left + actor.width / 2;
            const y = top + actor.height / 2;
            touch.notify_touch_down(GLib.get_monotonic_time(), 0, x, y);
            await wait(80);
            if (move) {
                touch.notify_touch_motion(GLib.get_monotonic_time(), 0, x + move, y);
                await wait(80);
            }
            touch.notify_touch_up(GLib.get_monotonic_time(), 0);
            await wait(180);
        };
        await wait(250);
        for (const apps of [false, true]) {
            if (apps)
                Main.overview.showApps();
            else
                Main.overview.show();
            await wait(850);
            if (!Main.overview.visible || !tool.button.mapped ||
                (apps && !Main.overview.dash.showAppsButton.checked))
                throw new Error('Floating button missing in Overview or All Apps');
            const cover = new Clutter.Actor({reactive: true, width: 1280, height: 800});
            Main.layoutManager.addTopChrome(cover);
            await wait(120);
            await tap(tool.button);
            if (!tool.bar.mapped || !tool.button.mapped)
                throw new Error('New Shell layer covered the floating controls');
            await tap(tool.button);
            cover.destroy();
            Main.overview.hide();
            await wait(750);
        }
        this._settings.set_boolean('game-mode', true);
        await wait(200);
        if (this._frame.visible || !tool.button.mapped)
            throw new Error('Button visibility depends on dock visibility');
        if (!this._collapsed || !this._revealBounds || this._revealBounds.width >= this._frame.width)
            throw new Error('Game mode has no compact edge reveal zone');
        const gb = this._revealBounds;
        const gx = gb.x + gb.width / 2;
        const gy = gb.y + gb.height - 8;
        touch.notify_touch_down(GLib.get_monotonic_time(), 0, gx, gy);
        await wait(60);
        touch.notify_touch_motion(GLib.get_monotonic_time(), 0, gx, gy - 60);
        await wait(60);
        touch.notify_touch_up(GLib.get_monotonic_time(), 0);
        await wait(350);
        if (!this._frame.mapped || this._collapsed)
            throw new Error('Game mode edge swipe did not reveal the dock');
        this._settings.set_boolean('game-mode', false);
        await wait(300);
        const b = tool.bounds;
        for (const [dx, dy] of [[0, 0], [1, 0], [0, 1], [1, 1], [0.5, 0.5]]) {
            tool.move(b.x + b.width * dx, b.y + b.height * dy);
            await wait(80);
            await tap(tool.button);
            const {x, y, width, height} = tool.button;
            const [left, top] = tool.bar.get_transformed_position();
            const [w, h] = tool.bar.get_transformed_size();
            if (!tool.bar.mapped || !tool.button.mapped ||
                left < b.x - 1 || top < b.y - 1 ||
                left + w > b.x + b.width + width + 1 || top + h > b.y + b.height + height + 1 ||
                (left + w > x && left < x + width && top + h > y && top < y + height))
                throw new Error('Text menu overlaps its button or leaves the work area');
            await tap(tool.button);
            if (tool.bar.visible)
                throw new Error('Tapping the open text button failed to dismiss the menu');
        }
        tool.move(b.x + b.width, b.y + b.height);
        await wait(100);
        const oldX = tool.button.x;
        await tap(tool.button, -150);
        if (tool.bar.visible || tool.button.x > oldX - 100)
            throw new Error('Dragging the text button failed');
        const send = tool.sendKeys;
        const received = [];
        tool.sendKeys = (...keys) => received.push(keys);
        for (const item of tool.bar.get_children()) {
            await tap(tool.button);
            if (!tool.bar.mapped || !tool.button.visible)
                throw new Error('Text actions did not open');
            await tap(item);
            if (tool.bar.visible)
                throw new Error('Text actions did not close');
        }
        tool.sendKeys = send;
        const expected = [Clutter.KEY_a, Clutter.KEY_x, Clutter.KEY_c, Clutter.KEY_v];
        if (received.length !== 4 || received.some(([mod, key], i) =>
            mod !== Clutter.KEY_Control_L || key !== expected[i]))
            throw new Error('Incorrect editing shortcut');
        await wait(500);
        if (!Main.keyboard.visible)
            throw new Error('Floating button failed to summon keyboard');
        await tap(tool.button);
        await tap(tool.bar.get_last_child());
        await wait(1100);
        if (Main.keyboard.visible || tool.access.get_boolean('screen-keyboard-enabled'))
            throw new Error('Temporary keyboard setting was not restored');
        this._settings.reset('text-actions-position');
        this._settings.set_boolean('text-actions', false);
        if (tool.button.visible || tool.bar.visible)
            throw new Error('Disabled text button remained visible');
        this._settings.reset('text-actions');
    }

    async checkMinimize() {
        const launcher = new Gio.SubprocessLauncher({flags: Gio.SubprocessFlags.NONE});
        launcher.setenv('WAYLAND_DISPLAY', 'wayland-0', true);
        launcher.setenv('GDK_BACKEND', 'wayland', true);
        const client = launcher.spawnv(['gjs', '-m', GLib.get_home_dir() + '/client.js']);
        try {
            let win;
            for (let i = 0; i < 60 && !win; i++) {
                await wait(100);
                win = [...this._trackedWindows.keys()].find(w => w.title === 'Lapis Test');
            }
            if (!win)
                throw new Error('Test window did not appear');
            await wait(600);
            const checkIcon = () => {
                const face = this._dock.targets.get(win);
                const [valid, rect] = win.get_icon_geometry();
                if (!face?.mapped || !valid)
                    throw new Error('No minimize target for test window');
                const [x, y] = face.get_transformed_position();
                if (rect.x !== Math.round(x) || rect.y !== Math.round(y) ||
                    rect.y < this._frame.y || !rect.width || !rect.height)
                    throw new Error('Minimize target missed the app icon');
            };
            checkIcon();
            const [, original] = win.get_icon_geometry();
            this._settings.set_boolean('labels', true);
            await wait(350);
            checkIcon();
            const [, moved] = win.get_icon_geometry();
            if (original.equal(moved))
                throw new Error('Label layout did not relocate minimize target');
            this._settings.reset('labels');
            await wait(350);
            checkIcon();
            win.minimize();
            await wait(450);
            if (!win.minimized)
                throw new Error('Test window did not minimize');
            checkIcon();
            win.unminimize();
            await wait(450);
            if (win.minimized)
                throw new Error('Test window did not restore');
            checkIcon();
            this._settings.set_int('hide-mode', 1);
            this._stopHide();
            this._setCollapsed(true);
            await wait(400);
            const [valid] = win.get_icon_geometry();
            if (valid)
                throw new Error('Hidden dock kept stale minimize target');
            this._settings.set_int('hide-mode', 0);
            await wait(400);
            checkIcon();
            win.delete(global.get_current_time());
            await wait(400);
        } finally {
            if (client.get_identifier())
                client.force_exit();
        }
    }

    async checkEdges() {
        const s = this._settings;
        s.set_int('size', 3);
        s.set_int('hide-mode', 1);
        const touch = this.testTouch ??= global.stage.context.get_backend().get_default_seat()
            .create_virtual_device(Clutter.InputDeviceType.TOUCHSCREEN_DEVICE);
        for (const [index, size] of [[1, 32], [2, 59], [3, 96], [0, 53]]) {
            s.set_int('custom-size', size);
            s.set_int('bar-edge', index);
            this._stopHide();
            await wait(550);
            const edge = this._side;
            const monitor = Main.layoutManager.primaryMonitor;
            const area = edge.local(Main.layoutManager.getWorkAreaForMonitor(monitor.index));
            const frame = edge.local(this._frame);
            if (this._overview.width !== size || this._overview.height !== size ||
                frame.height !== size + 2 * s.get_int('padding') || area.y + area.height !== frame.y)
                throw new Error('Bad work area or custom target on ' + edge.name);
            this._setCollapsed(true);
            await wait(400);
            if (!this._collapsed || !this._revealBounds || edge.local(this._revealBounds).height !== 28 || this._reserved !== 0)
                throw new Error('Incorrect edge reveal zone on ' + edge.name);
            const b = this._revealBounds;
            const x = b.x + b.width / 2;
            const y = b.y + b.height / 2;
            const [mx, my] = edge.vertical ? [-60 * edge.sign, 0] : [0, -60 * edge.sign];
            touch.notify_touch_down(GLib.get_monotonic_time(), 0, x, y);
            await wait(80);
            touch.notify_touch_motion(GLib.get_monotonic_time(), 0, x + mx, y + my);
            await wait(80);
            touch.notify_touch_up(GLib.get_monotonic_time(), 0);
            await wait(400);
            if (!this._frame.visible || this._collapsed)
                throw new Error('Edge swipe failed on ' + edge.name);
        }
        for (const key of ['size', 'custom-size', 'bar-edge'])
            s.reset(key);
        s.set_int('hide-mode', 0);
        await wait(300);
    }

    async exercise() {
        this._settings.set_int('hide-mode', 0);
        this._settings.set_boolean('badges', true);
        await wait(1500);
        Main.overview.hide();
        await wait(800);
        await this.checkEdges();
        await this.checkMinimize();
        await this.checkQuickSettings();
        await this.checkGrip();
        await this.checkTextActions();
        this._settings.set_int('corners', 40);
        const frame = this._frame;
        this._settings.set_boolean('wallpaper-color', true);
        for (const radius of [42, 0, 12, 0, 28]) {
            this._settings.set_int('blur-radius', radius);
            await wait(100);
            const effect = this._backdrop.get_effect('lt-blur');
            if (effect && Clutter.ShaderEffect?.new_with_snippet &&
                !this._mask.get_effect('lt-round'))
                throw new Error('Missing rounded wallpaper clip');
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
        for (const index of [2, 3, 1, 0]) {
            this._settings.set_int('bar-edge', index);
            await wait(250);
            const area = Main.layoutManager.getWorkAreaForMonitor(0);
            const [x, y] = kb.get_transformed_position();
            const [w, h] = kb.get_transformed_size();
            if (x < area.x - 1 || x + w > area.x + area.width + 1 ||
                y < area.y - 1 || y + h > area.y + area.height + 1)
                throw new Error('Keyboard overlaps ' + this._side.name + ' dock');
        }
        this._run('keyboard');
        await wait(700);
        if (Main.keyboard.visible || !this._frame.visible)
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
for i in {1..100}; do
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
