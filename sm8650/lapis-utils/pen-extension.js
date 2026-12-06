import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';
import Shell from 'gi://Shell';
import St from 'gi://St';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as QuickSettings from 'resource:///org/gnome/shell/ui/quickSettings.js';

// Stock ZUI PenService toolbox (MenuItem.java). Rows implemented here have a
// desktop equivalent. Skipped, and why:
//   IDX_INK_MODE, handwriting IME: the retired Lenovo handwriting IME.
//   IDX_SMART_HUNTER: Lenovo-only app, nothing on this desktop handles it.
//   IDX_CIRCLE_TO_SEARCH, IDX_AI_STYLUS, IDX_SKETCH_TO_IMAGE: cloud features.
//   IDX_SMART_DOCUMENT: the Lineage tree hides it; no one handles the broadcast.
//   IDX_DEMO_PEN: retail demo.
//   IDX_REMOTE_CONTROL: pen buttons driving Android apps. Not implemented.
//   IDX_SWITCH: stock control that swaps the floating menu page.
// The shortcut button opens this toolbox. Barrel buttons on the digitizer
// (BTN_STYLUS / BTN_STYLUS2) are left as clicks.

const SUPPLY = '/sys/class/power_supply/tb520fu-pen';
const PEN_NAME = 'Lenovo Tab Pen Pro';
const FLOAT_SIZE = 40;
const IDLE_OPACITY = 70;
const ACTIVE_OPACITY = 255;
const ACTIONS = [
    ['screenshot', 'Screenshot', 'camera-photo-symbolic'],
    ['note', 'New note', 'text-editor-symbolic'],
    ['magnifier', 'Magnifier', 'zoom-in-symbolic'],
    ['easyjot', 'Easy Jot', 'document-edit-symbolic'],
    ['settings', 'Pen settings', 'emblem-system-symbolic'],
];
const PenIface = `
<node>
  <interface name="org.lapis.Pen">
    <method name="ShowToolbox"/>
    <method name="RunAction">
      <arg type="s" direction="in" name="name"/>
    </method>
    <method name="Dismiss"/>
    <method name="SetActive">
      <arg type="b" direction="in" name="active"/>
    </method>
  </interface>
</node>`;

const PenFloat = GObject.registerClass(
class PenFloat extends St.Widget {
    _init(onAction) {
        super._init({reactive: false, width: 0, height: 0});
        this._onAction = onAction;
        this._open = false;
        this._press = null;
        this._moved = false;
        this._penActive = false;
        this._fadeId = 0;
        this._placeIdle = 0;

        this._handle = new St.Button({
            style: `
                background-color: rgba(24, 24, 24, 0.94);
                border-radius: 20px;
                border: 2px solid rgba(255, 255, 255, 0.45);
                padding: 8px;
            `,
            child: new St.Icon({
                icon_name: 'input-tablet-symbolic',
                icon_size: 20,
            }),
            can_focus: true,
            track_hover: true,
        });
        this._handle.set_size(FLOAT_SIZE, FLOAT_SIZE);
        this._handle.opacity = IDLE_OPACITY;

        this._menu = new St.BoxLayout({
            orientation: Clutter.Orientation.VERTICAL,
            visible: false,
            reactive: true,
            style: 'spacing: 8px;',
        });
        for (const [name, label, icon] of ACTIONS) {
            const row = new St.BoxLayout();
            row.add_child(new St.Icon({icon_name: icon, icon_size: 20}));
            row.add_child(new St.Label({text: label, style: 'padding-left: 10px;'}));
            const button = new St.Button({
                style: `
                    background-color: rgba(24, 24, 24, 0.94);
                    border-radius: 18px;
                    padding: 10px 16px;
                    color: white;
                `,
                child: row,
                can_focus: true,
            });
            button.connect('clicked', () => {
                this.closeMenu();
                try {
                    this._onAction(name);
                } catch (e) {
                    log(`pen: ${name} ${e}`);
                }
            });
            this._menu.add_child(button);
        }

        // trackFullscreen makes the shell set visible=true whenever no
        // window is fullscreen, so hide() cannot keep the menu closed.
        this._menu.hide();
        this._menuOnStage = false;
        this._chrome = {trackFullscreen: false, affectsStruts: false};
        Main.layoutManager.addChrome(this._handle, this._chrome);
        this._handle.set_clip(0, 0, FLOAT_SIZE, FLOAT_SIZE);
        this._handle.connect('captured-event', (actor, event) => this._onHandleEvent(event));

        this._restore();
        this._place();
        log('pen: floating icon');
    }

    _configFile() {
        const dir = GLib.build_filenamev([GLib.get_user_config_dir(), 'lapis']);
        GLib.mkdir_with_parents(dir, 0o755);
        return Gio.File.new_for_path(GLib.build_filenamev([dir, 'pen-float.json']));
    }

    _restore() {
        const monitor = Main.layoutManager.primaryMonitor;
        this._hx = monitor.x + monitor.width - FLOAT_SIZE - 24;
        this._hy = monitor.y + Math.floor(monitor.height / 2) - FLOAT_SIZE / 2;
        try {
            const [, bytes] = this._configFile().load_contents(null);
            const saved = JSON.parse(new TextDecoder().decode(bytes));
            if (Number.isFinite(saved.x) && Number.isFinite(saved.y)) {
                this._hx = saved.x;
                this._hy = saved.y;
            }
        } catch (e) {
            // First run has no saved corner.
        }
    }

    _save() {
        try {
            this._configFile().replace_contents(
                JSON.stringify({x: this._hx, y: this._hy}),
                null, false, Gio.FileCreateFlags.REPLACE_DESTINATION, null);
        } catch (e) {
            log(`pen: save position ${e}`);
        }
    }

    _clamp() {
        const monitor = Main.layoutManager.primaryMonitor;
        const width = this._handle.get_width() || FLOAT_SIZE;
        const height = this._handle.get_height() || FLOAT_SIZE;
        this._hx = Math.round(Math.max(monitor.x + 8, Math.min(
            this._hx, monitor.x + monitor.width - width - 8)));
        this._hy = Math.round(Math.max(monitor.y + 8, Math.min(
            this._hy, monitor.y + monitor.height - height - 8)));
    }

    _place() {
        this._clamp();
        this._handle.set_position(this._hx, this._hy);
        if (!this._menu.visible)
            return;
        const handleWidth = this._handle.get_width() || FLOAT_SIZE;
        const handleHeight = this._handle.get_height() || FLOAT_SIZE;
        const menuWidth = this._menu.get_width();
        const menuHeight = this._menu.get_height();
        const monitor = Main.layoutManager.primaryMonitor;
        let x = this._hx + handleWidth - menuWidth;
        let y = this._hy - menuHeight - 10;
        x = Math.max(monitor.x + 8, Math.min(x, monitor.x + monitor.width - menuWidth - 8));
        if (y < monitor.y + 8)
            y = this._hy + handleHeight + 10;
        this._menu.set_position(Math.round(x), Math.round(y));
    }

    _coords(event) {
        try {
            const coords = event.get_coords();
            if (Array.isArray(coords))
                return coords;
            if (coords && typeof coords.get_x === 'function')
                return [coords.get_x(), coords.get_y()];
        } catch (e) {
            log(`pen: coords ${e}`);
        }
        return null;
    }

    _onHandleEvent(event) {
        const type = event.type();
        const begin = type === Clutter.EventType.BUTTON_PRESS
            || type === Clutter.EventType.TOUCH_BEGIN;
        const move = type === Clutter.EventType.MOTION
            || type === Clutter.EventType.TOUCH_UPDATE;
        const end = type === Clutter.EventType.BUTTON_RELEASE
            || type === Clutter.EventType.TOUCH_END;
        const cancel = type === Clutter.EventType.TOUCH_CANCEL;
        if (!begin && !move && !end && !cancel)
            return Clutter.EVENT_PROPAGATE;

        const coords = this._coords(event);
        if (begin && coords) {
            this._press = [coords[0], coords[1], this._hx, this._hy];
            this._moved = false;
            this._refreshOpacity();
            return Clutter.EVENT_STOP;
        }
        if (move && this._press && coords) {
            const dx = coords[0] - this._press[0];
            const dy = coords[1] - this._press[1];
            if (Math.hypot(dx, dy) > 8)
                this._moved = true;
            if (this._moved) {
                this._hx = this._press[2] + dx;
                this._hy = this._press[3] + dy;
                this._place();
            }
            return Clutter.EVENT_STOP;
        }
        if (end) {
            const moved = this._moved;
            if (moved)
                this._save();
            this._press = null;
            this._moved = false;
            if (!moved)
                this.toggle();
            else
                this._refreshOpacity();
            return Clutter.EVENT_STOP;
        }
        if (cancel) {
            this._press = null;
            this._moved = false;
            this._refreshOpacity();
            return Clutter.EVENT_STOP;
        }
        return Clutter.EVENT_PROPAGATE;
    }

    toggle() {
        // Close whenever the list is on screen, even if a previous open
        // left the flag unset.
        if (this._menu.get_parent())
            this.closeMenu();
        else
            this.openMenu();
        log(this._open ? 'pen: toolbox' : 'pen: toolbox closed');
    }

    openMenu() {
        this._open = true;
        if (!this._menu.get_parent()) {
            Main.layoutManager.addChrome(this._menu, this._chrome);
            this._menuOnStage = true;
        }
        this._menu.show();
        const parent = this._handle.get_parent();
        if (parent)
            parent.set_child_above_sibling(this._handle, null);
        this._place();
        this._refreshOpacity();
        if (this._placeIdle)
            GLib.source_remove(this._placeIdle);
        this._placeIdle = GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
            this._placeIdle = 0;
            if (this._open)
                this._place();
            return GLib.SOURCE_REMOVE;
        });
    }

    closeMenu() {
        this._open = false;
        this._menu.hide();
        if (this._menu.get_parent()) {
            try {
                Main.layoutManager.removeChrome(this._menu);
            } catch (e) {
                log(`pen: remove menu ${e}`);
                this._menu.get_parent()?.remove_child(this._menu);
            }
        }
        this._menuOnStage = false;
        this._refreshOpacity();
    }

    setPenActive(active) {
        this._penActive = !!active;
        this._refreshOpacity();
    }

    _fadeTo(opacity, duration) {
        this._handle.ease({
            opacity,
            duration,
            mode: Clutter.AnimationMode.EASE_OUT_QUAD,
        });
    }

    _refreshOpacity() {
        if (this._fadeId) {
            GLib.source_remove(this._fadeId);
            this._fadeId = 0;
        }
        const solid = this._open || this._penActive || this._press;
        if (solid) {
            this._fadeTo(ACTIVE_OPACITY, 140);
            return;
        }
        this._fadeId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 1200, () => {
            this._fadeId = 0;
            if (!this._open && !this._penActive && !this._press)
                this._fadeTo(IDLE_OPACITY, 450);
            return GLib.SOURCE_REMOVE;
        });
    }

    destroy() {
        if (this._fadeId) {
            GLib.source_remove(this._fadeId);
            this._fadeId = 0;
        }
        if (this._placeIdle) {
            GLib.source_remove(this._placeIdle);
            this._placeIdle = 0;
        }
        this._open = false;
        if (this._menu.get_parent()) {
            try {
                Main.layoutManager.removeChrome(this._menu);
            } catch (e) {
                log(`pen: remove menu ${e}`);
            }
        }
        if (this._handle.get_parent()) {
            try {
                Main.layoutManager.removeChrome(this._handle);
            } catch (e) {
                log(`pen: remove handle ${e}`);
            }
        }
        this._menu.destroy();
        this._handle.destroy();
        super.destroy();
    }
});

const PenIndicator = GObject.registerClass(
class PenIndicator extends QuickSettings.SystemIndicator {
    _init() {
        super._init();

        this._toggle = new QuickSettings.QuickToggle({
            title: 'Tab Pen Pro',
            icon_name: 'input-tablet-symbolic',
            toggle_mode: false,
        });
        this._toggle.connect('clicked', () => this.openToolbox());
        this.quickSettingsItems.push(this._toggle);

        this._icon = this._addIndicator();
        this._icon.icon_name = 'input-tablet-symbolic';
        this.connect('button-release-event', () => {
            this.openToolbox();
            return Clutter.EVENT_STOP;
        });

        this._stateKey = '';
        this._bluezError = '';
        this._bluezPending = false;
        this._disposed = false;
        this._cancellable = new Gio.Cancellable();
        this._float = new PenFloat(name => this.action(name));
        this._sync();
        this._timer = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 2, () => {
            this._sync();
            return GLib.SOURCE_CONTINUE;
        });

        Main.panel.statusArea.quickSettings.addExternalIndicator(this);
    }

    _readText(path) {
        const [, bytes] = Gio.File.new_for_path(path).load_contents(null);
        return new TextDecoder().decode(bytes).trim();
    }

    _supply() {
        const capFile = Gio.File.new_for_path(`${SUPPLY}/capacity`);
        if (!capFile.query_exists(null))
            return null;
        const capacity = parseInt(this._readText(`${SUPPLY}/capacity`), 10);
        const status = this._readText(`${SUPPLY}/status`);
        return {
            percent: Number.isNaN(capacity) ? null : capacity,
            status,
            docked: true,
        };
    }

    _bluez() {
        if (this._bluezPending || this._disposed)
            return;
        this._bluezPending = true;
        this._bluezGen = (this._bluezGen || 0) + 1;
        const gen = this._bluezGen;
        Gio.DBus.system.call(
            'org.bluez',
            '/',
            'org.freedesktop.DBus.ObjectManager',
            'GetManagedObjects',
            null,
            new GLib.VariantType('(a{oa{sa{sv}}})'),
            Gio.DBusCallFlags.NONE,
            800,
            this._cancellable,
            (connection, result) => {
                this._bluezPending = false;
                if (this._disposed || gen !== this._bluezGen)
                    return;
                try {
                    const reply = connection.call_finish(result);
                    this._bluezError = '';
                    const [objects] = reply.deep_unpack();
                    for (const ifaces of Object.values(objects)) {
                        const dev = ifaces['org.bluez.Device1'];
                        if (!dev || dev.Name !== PEN_NAME || !dev.Connected)
                            continue;
                        const bat = ifaces['org.bluez.Battery1'];
                        const percent = bat && bat.Percentage != null
                            ? Number(bat.Percentage) : null;
                        this._show({percent, status: '', docked: false});
                        return;
                    }
                    this._show(null);
                } catch (e) {
                    if (e.matches?.(Gio.IOErrorEnum, Gio.IOErrorEnum.CANCELLED))
                        return;
                    const msg = `${e}`;
                    if (msg !== this._bluezError) {
                        this._bluezError = msg;
                        log(`pen: bluez ${msg}`);
                    }
                    this._show(null);
                }
            });
    }

    _sync() {
        let info = null;
        try {
            info = this._supply();
        } catch (e) {
            log(`pen: supply ${e}`);
        }
        if (info) {
            this._bluezGen = (this._bluezGen || 0) + 1;
            this._show(info);
            return;
        }
        this._bluez();
    }

    _show(info) {
        const present = info !== null;
        this._icon.visible = present;
        this._toggle.visible = present;
        if (!present) {
            if (this._stateKey !== '') {
                this._stateKey = '';
                log('pen: hidden');
            }
            return;
        }

        const percent = info.percent;
        const charging = info.status === 'Charging' || info.status === 'Full';
        const step = percent == null ? null : Math.max(0, Math.min(100, Math.round(percent / 10) * 10));
        if (step != null) {
            const icon = charging
                ? `battery-level-${step}-charging-symbolic`
                : `battery-level-${step}-symbolic`;
            this._icon.icon_name = icon;
            this._toggle.icon_name = icon;
        } else {
            this._icon.icon_name = 'input-tablet-symbolic';
            this._toggle.icon_name = 'input-tablet-symbolic';
        }

        const bits = [];
        if (info.docked)
            bits.push('Docked');
        if (percent != null)
            bits.push(`${percent}%`);
        if (info.status)
            bits.push(info.status.toLowerCase());
        const detail = bits.join(', ');
        this._toggle.title = 'Tab Pen Pro';
        this._toggle.subtitle = detail;

        const key = `${info.docked}:${percent}:${info.status}`;
        if (key !== this._stateKey) {
            this._stateKey = key;
            log(`pen: ${detail}`);
        }
    }

    openToolbox() {
        this._float?.toggle();
    }

    dismiss() {
        this._float?.closeMenu();
        try {
            if (Main.screenshotUI?.visible)
                Main.screenshotUI.close(true);
        } catch (e) {
            log(`pen: dismiss screenshot ${e}`);
        }
    }

    action(name) {
        switch (name) {
        case 'screenshot':
            this._screenshot();
            break;
        case 'note':
            this._note();
            break;
        case 'magnifier':
            this._magnifier();
            break;
        case 'easyjot':
            this._easyJot();
            break;
        case 'settings':
            this._launch('page.lapis.Pen.desktop', []);
            log('pen: settings');
            break;
        default:
            log(`pen: unknown action ${name}`);
        }
    }

    _screenshot() {
        // GNOME 51: Main.screenshotUI.open() is the interactive capture UI.
        // org.gnome.Magnifier is not on the bus in this shell; zoom is below.
        Main.screenshotUI.open().then(() => {
            log('pen: screenshot ui');
        }).catch(e => {
            log(`pen: screenshot ${e}`);
        });
    }

    _launch(desktop, files) {
        const app = Gio.DesktopAppInfo.new(desktop);
        if (!app)
            throw new Error(`${desktop} is not installed`);
        let context = null;
        try {
            context = global.create_app_launch_context(0, -1);
        } catch (e) {
            context = null;
        }
        app.launch(files, context);
    }

    _note() {
        this._launch('org.gnome.TextEditor.desktop', []);
        log('pen: note');
    }

    _magnifier() {
        const mag = Main.magnifier;
        if (!mag)
            throw new Error('shell magnifier is missing');
        const next = !mag.isActive();
        mag.setActive(next);
        log(`pen: magnifier ${next ? 'on' : 'off'}`);
    }

    _easyJot() {
        // The screenshot D-Bus API only accepts the portal and media-keys.
        // The shell captures in-process the same way its own service does.
        const dir = GLib.get_user_special_dir(GLib.UserDirectory.DIRECTORY_PICTURES)
            || `${GLib.get_home_dir()}/Pictures`;
        GLib.mkdir_with_parents(dir, 0o755);
        const stamp = GLib.DateTime.new_now_local().format('%Y%m%d-%H%M%S');
        const path = `${dir}/EasyJot-${stamp}.png`;
        const file = Gio.File.new_for_path(path);
        const stream = file.replace(null, false, Gio.FileCreateFlags.NONE, null);
        const shooter = new Shell.Screenshot();
        const sound = Gio.File.new_for_path(`${global.datadir}/sounds/screen-capture.oga`);
        if (sound.query_exists(null)) {
            shooter.connect('screenshot_taken', () => {
                global.display.get_sound_player().play_from_file(
                    sound, 'Screenshot taken', null);
            });
        }
        shooter.screenshot(false, stream).then(() => {
            stream.close(null);
            this._launch('org.gnome.Loupe.desktop', [file]);
            log(`pen: easy jot ${path}`);
        }).catch(e => {
            try {
                stream.close(null);
            } catch (err) {
                log(`pen: easy jot stream ${err}`);
            }
            log(`pen: easy jot ${e}`);
        });
    }

    destroy() {
        this._disposed = true;
        this._cancellable?.cancel();
        if (this._timer) {
            GLib.source_remove(this._timer);
            this._timer = 0;
        }
        this._float?.destroy();
        this._float = null;
        this.quickSettingsItems.forEach(item => item.destroy());
        super.destroy();
    }
});

export default class PenExtension extends Extension {
    enable() {
        this._indicator = new PenIndicator();
        this._dbus = Gio.DBusExportedObject.wrapJSObject(PenIface, this);
        this._dbus.export(Gio.DBus.session, '/org/lapis/Pen');
    }

    disable() {
        this._dbus?.unexport();
        this._dbus = null;
        this._indicator?.destroy();
        this._indicator = null;
    }

    ShowToolbox() {
        this._indicator?.openToolbox();
    }

    RunAction(name) {
        this._indicator?.action(name);
    }

    Dismiss() {
        this._indicator?.dismiss();
        log('pen: dismiss');
    }

    SetActive(active) {
        this._indicator?._float?.setPenActive(active);
    }
}
