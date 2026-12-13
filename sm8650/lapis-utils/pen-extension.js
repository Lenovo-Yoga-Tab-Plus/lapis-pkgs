import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';
import Shell from 'gi://Shell';
import St from 'gi://St';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as PopupMenu from 'resource:///org/gnome/shell/ui/popupMenu.js';
import * as QuickSettings from 'resource:///org/gnome/shell/ui/quickSettings.js';

// Stock ZUI PenService toolbox (MenuItem.java). Rows implemented here have a
// desktop equivalent. Skipped, and why:
//   IDX_INK_MODE, handwriting IME: the retired Lenovo handwriting IME.
//   IDX_SMART_HUNTER: Lenovo-only app, nothing on this desktop handles it.
//   IDX_CIRCLE_TO_SEARCH, IDX_AI_STYLUS, IDX_SKETCH_TO_IMAGE: cloud features.
//   IDX_SMART_DOCUMENT: the Lineage tree hides it; no one handles the broadcast.
//   IDX_DEMO_PEN: retail demo.
//   IDX_SWITCH: stock control that swaps the floating menu page.
// The shortcut button opens this toolbox. Barrel buttons on the digitizer
// (BTN_STYLUS / BTN_STYLUS2) are left as clicks.

const SUPPLY = '/sys/class/power_supply/tb520fu-pen';
const PEN_NAME = 'Lenovo Tab Pen Pro';
const FLOAT_SIZE = 42;
const EDGE_MARGIN = 10;
const IDLE_OPACITY = 80;
const ACTIVE_OPACITY = 255;

const ACTIONS = [
    ['screenshot', 'Screenshot', 'camera-photo-symbolic'],
    ['easyjot', 'Easy Jot', 'document-edit-symbolic'],
    ['note', 'New note', 'text-editor-symbolic'],
    ['magnifier', 'Magnifier', 'zoom-in-symbolic'],
    ['overview', 'Overview', 'view-grid-symbolic'],
    ['settings', 'Pen settings', 'emblem-system-symbolic'],
];

const NOTE_FALLBACKS = [
    'com.github.flxzt.rnote.desktop',
    'com.github.xournalpp.xournalpp.desktop',
    'org.gnome.TextEditor.desktop',
];

const EASYJOT_FALLBACKS = [
    'com.github.flxzt.rnote.desktop',
    'com.github.xournalpp.xournalpp.desktop',
    'com.github.maoschanz.drawing.desktop',
    'org.gimp.GIMP.desktop',
    'org.gnome.Loupe.desktop',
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
        this._snapEdge = true;
        this._floatVisible = true;
        this._fadeId = 0;
        this._placeIdle = 0;
        this._hx = 0;
        this._hy = 0;

        this._handle = new St.Button({
            style: `
                background-color: rgba(24, 24, 24, 0.94);
                border-radius: 21px;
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
        this._handle.connect('captured-event', (_actor, event) => this._onHandleEvent(event));

        this._monitorsChangedId = Main.layoutManager.connect('monitors-changed', () => {
            this._onMonitorsChanged();
        });
        this._fullscreenChangedId = global.display.connect('in-fullscreen-changed', () => {
            this._syncHandleVisibility();
        });

        this._restore();
        this._place();
        this._syncHandleVisibility();
        log('pen: floating icon');
    }

    _configFile() {
        const dir = GLib.build_filenamev([GLib.get_user_config_dir(), 'lapis']);
        GLib.mkdir_with_parents(dir, 0o755);
        return Gio.File.new_for_path(GLib.build_filenamev([dir, 'pen-float.json']));
    }

    _monitor() {
        return Main.layoutManager.primaryMonitor
            || Main.layoutManager.monitors?.[0]
            || null;
    }

    _restore() {
        const monitor = this._monitor();
        if (!monitor)
            return;
        this._hx = monitor.x + monitor.width - FLOAT_SIZE - EDGE_MARGIN;
        this._hy = monitor.y + Math.floor(monitor.height / 2) - Math.floor(FLOAT_SIZE / 2);
        try {
            const [, bytes] = this._configFile().load_contents(null);
            const saved = JSON.parse(new TextDecoder().decode(bytes));
            if (Number.isFinite(saved.x) && Number.isFinite(saved.y)) {
                this._hx = saved.x;
                this._hy = saved.y;
            }
        } catch (_e) {
            // First run has no saved position.
        }
    }

    _save() {
        try {
            this._configFile().replace_contents(
                JSON.stringify({x: Math.round(this._hx), y: Math.round(this._hy)}),
                null, false, Gio.FileCreateFlags.REPLACE_DESTINATION, null);
        } catch (e) {
            log(`pen: save position ${e}`);
        }
    }

    _clamp() {
        const monitor = this._monitor();
        if (!monitor)
            return false;
        const width = this._handle.get_width() || FLOAT_SIZE;
        const height = this._handle.get_height() || FLOAT_SIZE;
        this._hx = Math.round(Math.max(monitor.x + EDGE_MARGIN, Math.min(
            this._hx, monitor.x + monitor.width - width - EDGE_MARGIN)));
        this._hy = Math.round(Math.max(monitor.y + EDGE_MARGIN, Math.min(
            this._hy, monitor.y + monitor.height - height - EDGE_MARGIN)));
        return true;
    }

    _snapTargetX() {
        const monitor = this._monitor();
        if (!monitor)
            return this._hx;
        const width = this._handle.get_width() || FLOAT_SIZE;
        const leftEdge = monitor.x + EDGE_MARGIN;
        const rightEdge = monitor.x + monitor.width - width - EDGE_MARGIN;
        const center = this._hx + width / 2;
        return center < monitor.x + monitor.width / 2 ? leftEdge : rightEdge;
    }

    _onMonitorsChanged() {
        if (!this._monitor())
            return;
        if (this._snapEdge)
            this._hx = this._snapTargetX();
        this._place();
    }

    setSnapEdge(enabled) {
        this._snapEdge = !!enabled;
        if (this._snapEdge) {
            this._hx = this._snapTargetX();
            this._place();
        }
    }

    _isMonitorFullscreen() {
        return !!this._monitor()?.inFullscreen;
    }

    _syncHandleVisibility() {
        if (!this._floatVisible || this._isMonitorFullscreen()) {
            this.closeMenu();
            this._handle.hide();
        } else {
            this._handle.show();
            this._place();
        }
    }

    setHandleVisible(visible) {
        this._floatVisible = !!visible;
        this._syncHandleVisibility();
    }

    _place() {
        if (!this._clamp())
            return;
        this._handle.set_position(this._hx, this._hy);
        if (!this._menu.visible)
            return;
        const monitor = this._monitor();
        if (!monitor)
            return;
        const handleWidth = this._handle.get_width() || FLOAT_SIZE;
        const handleHeight = this._handle.get_height() || FLOAT_SIZE;
        const menuWidth = this._menu.get_width();
        const menuHeight = this._menu.get_height();
        let x = this._hx + handleWidth - menuWidth;
        let y = this._hy - menuHeight - 10;
        if (this._hx < monitor.x + monitor.width / 2)
            x = this._hx;
        x = Math.max(monitor.x + EDGE_MARGIN, Math.min(x, monitor.x + monitor.width - menuWidth - EDGE_MARGIN));
        if (y < monitor.y + EDGE_MARGIN)
            y = this._hy + handleHeight + 10;
        if (y + menuHeight > monitor.y + monitor.height - EDGE_MARGIN)
            y = Math.max(monitor.y + EDGE_MARGIN, monitor.y + monitor.height - menuHeight - EDGE_MARGIN);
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
            if (moved) {
                if (this._snapEdge) {
                    this._hx = this._snapTargetX();
                    this._clamp();
                    this._handle.ease({
                        x: this._hx,
                        y: this._hy,
                        duration: 180,
                        mode: Clutter.AnimationMode.EASE_OUT_QUAD,
                        onComplete: () => this._place(),
                    });
                }
                this._save();
            }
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
        if (this._monitorsChangedId) {
            Main.layoutManager.disconnect(this._monitorsChangedId);
            this._monitorsChangedId = 0;
        }
        if (this._fullscreenChangedId) {
            global.display.disconnect(this._fullscreenChangedId);
            this._fullscreenChangedId = 0;
        }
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

        this._cfg = {
            palm: false,
            float_visible: true,
            snap_edge: true,
            note_app: '',
            easyjot_app: '',
        };
        this._suppressCfg = false;
        this._stateKey = '';
        this._bluezError = '';
        this._bluezPending = false;
        this._disposed = false;
        this._cancellable = new Gio.Cancellable();

        this._toggle = new QuickSettings.QuickMenuToggle({
            title: 'Tab Pen Pro',
            subtitle: 'Ready',
            iconName: 'input-tablet-symbolic',
            toggleMode: false,
        });
        this._toggle.menu.setHeader('input-tablet-symbolic', 'Tab Pen Pro', 'Quick controls');

        this._floatSwitch = new PopupMenu.PopupSwitchMenuItem('Floating Toolbox', true);
        this._floatSwitch.connect('toggled', (_item, state) => {
            if (this._suppressCfg)
                return;
            this._cfg.float_visible = state;
            this._float?.setHandleVisible(state);
            this._saveConfigPatch({float_visible: state});
        });
        this._toggle.menu.addMenuItem(this._floatSwitch);

        this._palmSwitch = new PopupMenu.PopupSwitchMenuItem('Palm Rejection', false);
        this._palmSwitch.connect('toggled', (_item, state) => {
            if (this._suppressCfg)
                return;
            this._cfg.palm = state;
            this._saveConfigPatch({palm: state});
        });
        this._toggle.menu.addMenuItem(this._palmSwitch);

        this._toggle.menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());

        for (const [name, label] of [
            ['screenshot', 'Screenshot'],
            ['easyjot', 'Easy Jot'],
            ['note', 'New Note'],
            ['magnifier', 'Magnifier'],
        ]) {
            const item = new PopupMenu.PopupMenuItem(label);
            item.connect('activate', () => {
                Main.panel.closeQuickSettings();
                try {
                    this.action(name);
                } catch (e) {
                    log(`pen: ${name} ${e}`);
                }
            });
            this._toggle.menu.addMenuItem(item);
        }

        this._toggle.menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());

        const settingsItem = new PopupMenu.PopupMenuItem('Pen Settings…');
        settingsItem.connect('activate', () => {
            Main.panel.closeQuickSettings();
            try {
                this.action('settings');
            } catch (e) {
                log(`pen: settings ${e}`);
            }
        });
        this._toggle.menu.addMenuItem(settingsItem);

        this._toggle.connect('clicked', () => {
            Main.panel.closeQuickSettings();
            this.openToolbox();
        });
        this.quickSettingsItems.push(this._toggle);

        this._icon = this._addIndicator();
        this._icon.icon_name = 'input-tablet-symbolic';
        this._icon.visible = false;
        this.connect('button-release-event', () => {
            this.openToolbox();
            return Clutter.EVENT_STOP;
        });

        this._float = new PenFloat(name => this.action(name));
        this._watchConfig();
        this._sync();
        // BlueZ GetManagedObjects is asynchronous. Polling it every
        // couple of seconds stalls the shell when the reply is slow.
        this._timer = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 15, () => {
            this._sync();
            return GLib.SOURCE_CONTINUE;
        });

        Main.panel.statusArea.quickSettings.addExternalIndicator(this);
    }

    _penConfigFile() {
        const dir = GLib.build_filenamev([GLib.get_user_config_dir(), 'lapis']);
        GLib.mkdir_with_parents(dir, 0o755);
        return Gio.File.new_for_path(GLib.build_filenamev([dir, 'pen.json']));
    }

    _watchConfig() {
        const file = this._penConfigFile();
        this._cfgFile = file;
        try {
            this._cfgMonitor = file.get_parent().monitor_directory(Gio.FileMonitorFlags.NONE, null);
            this._cfgMonitor.connect('changed', (_monitor, changed) => {
                if (changed?.get_basename() === 'pen.json')
                    this._loadConfig();
            });
        } catch (e) {
            log(`pen: watch config ${e}`);
        }
        this._loadConfig();
    }

    _loadConfig() {
        const file = this._cfgFile || this._penConfigFile();
        file.load_contents_async(this._cancellable, (source, result) => {
            let bytes = null;
            try {
                [, bytes] = source.load_contents_finish(result);
            } catch (_e) {
                return;
            }
            if (this._disposed)
                return;
            try {
                const raw = JSON.parse(new TextDecoder().decode(bytes));
                if (!raw || typeof raw !== 'object')
                    return;
                this._cfg = {
                    palm: Boolean(raw.palm),
                    float_visible: raw.float_visible !== false,
                    snap_edge: raw.snap_edge !== false,
                    note_app: typeof raw.note_app === 'string' ? raw.note_app : '',
                    easyjot_app: typeof raw.easyjot_app === 'string' ? raw.easyjot_app : '',
                };
                this._suppressCfg = true;
                this._floatSwitch.setToggleState(this._cfg.float_visible);
                this._palmSwitch.setToggleState(this._cfg.palm);
                this._suppressCfg = false;
                this._float?.setSnapEdge(this._cfg.snap_edge);
                this._float?.setHandleVisible(this._cfg.float_visible);
            } catch (e) {
                log(`pen: parse config ${e}`);
            }
        });
    }

    _saveConfigPatch(patch) {
        const file = this._cfgFile || this._penConfigFile();
        let data = {};
        try {
            const [, bytes] = file.load_contents(null);
            const parsed = JSON.parse(new TextDecoder().decode(bytes));
            if (parsed && typeof parsed === 'object')
                data = parsed;
        } catch (_e) {
            data = {};
        }
        Object.assign(data, patch);
        try {
            file.replace_contents(
                `${JSON.stringify(data, null, 2)}\n`,
                null, false, Gio.FileCreateFlags.REPLACE_DESTINATION, null);
        } catch (e) {
            log(`pen: save config ${e}`);
        }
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
        this._toggle.visible = true;
        if (!present) {
            this._toggle.iconName = 'input-tablet-symbolic';
            this._toggle.subtitle = this._cfg.palm ? 'Palm rejection on' : 'Ready';
            this._toggle.menu.setHeader('input-tablet-symbolic', 'Tab Pen Pro', 'Quick controls');
            if (this._stateKey !== '') {
                this._stateKey = '';
                log('pen: idle');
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
            this._toggle.iconName = icon;
        } else {
            this._icon.icon_name = 'input-tablet-symbolic';
            this._toggle.iconName = 'input-tablet-symbolic';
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
        this._toggle.subtitle = detail || 'Connected';
        this._toggle.menu.setHeader('input-tablet-symbolic', 'Tab Pen Pro', detail || 'Connected');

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
        case 'overview':
            Main.overview.toggle();
            log('pen: overview');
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
        } catch (_e) {
            context = null;
        }
        app.launch(files, context);
    }

    _launchFirst(candidates, files) {
        for (const desktop of candidates) {
            if (!desktop)
                continue;
            const app = Gio.DesktopAppInfo.new(desktop);
            if (app) {
                let context = null;
                try {
                    context = global.create_app_launch_context(0, -1);
                } catch (_e) {
                    context = null;
                }
                app.launch(files, context);
                return desktop;
            }
        }
        throw new Error(`none of [${candidates.join(', ')}] installed`);
    }

    _note() {
        const used = this._launchFirst([this._cfg.note_app, ...NOTE_FALLBACKS], []);
        log(`pen: note (${used})`);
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
            const used = this._launchFirst([this._cfg.easyjot_app, ...EASYJOT_FALLBACKS], [file]);
            log(`pen: easy jot ${path} (${used})`);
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
        this._cfgMonitor?.cancel();
        this._cfgMonitor = null;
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
