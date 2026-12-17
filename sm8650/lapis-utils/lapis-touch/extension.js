// SPDX-License-Identifier: GPL-2.0-only
import Clutter from 'gi://Clutter';
import GLib from 'gi://GLib';
import Gio from 'gi://Gio';
import Meta from 'gi://Meta';
import Shell from 'gi://Shell';
import St from 'gi://St';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {Dock} from './dock.js';
import {actions, gesture, HOLD_MS, placement, meetsDock, fitAboveDock} from './gestures.js';

const center = Clutter.ActorAlign.CENTER;
const column = Clutter.Orientation.VERTICAL;

function icon(name, size = 22) {
    return new St.Icon({icon_name: name + '-symbolic', icon_size: size});
}

function button(label, child, callback, style = 'lt-key') {
    const actor = new St.Button({accessible_name: label, child, style_class: style,
        can_focus: true, x_align: center, y_align: center});
    actor.connect('clicked', callback);
    return actor;
}

function maximized(win) {
    return win?.is_maximized?.() ?? (win?.get_maximized?.() === Meta.MaximizeFlags?.BOTH);
}

export default class LapisTouch extends Extension {
    enable() {
        this._settings = this.getSettings();
        this._signals = [];
        this._motion = St.Settings.get();
        this._scale = St.ThemeContext.get_for_stage(global.stage);
        this._watch(this._settings, 'changed', (_s, key) => {
            if (key === 'speed')
                this._speed();
            else if (key === 'blur-radius' || key === 'tint-opacity')
                this._updateBlur();
            else
                this._build();
        });
        for (const [source, signal] of [
            [Main.layoutManager, 'monitors-changed'],
            [global.display, 'in-fullscreen-changed'], [Main.keyboard, 'visibility-changed'],
            [Main.sessionMode, 'updated'],
        ])
            this._watch(source, signal, () => this._position());
        this._trackedWindows = new Map();
        this._watch(global.display, 'window-created', (_display, win) => this._trackWindow(win));
        this._watch(global.workspace_manager, 'active-workspace-changed', () => this._queueWindows());
        this._watch(global.display, 'grab-op-begin', (_display, win) => {
            this._dragged = win;
        });
        this._watch(global.display, 'grab-op-end', () => {
            this._dragged = null;
            this._queueWindows();
        });
        for (const win of this._windows())
            this._trackWindow(win);
        for (const signal of ['showing', 'hidden']) {
            this._watch(Main.overview, signal, () => {
                if (this._settings.get_boolean('compact'))
                    this._build();
                else
                    this._position();
            });
        }
        this._watch(this._motion, 'notify::enable-animations', () => {
            if (!this._motion.enable_animations) {
                if (this._stroke)
                    this._stroke.animate = false;
                this._resetLine(false);
            }
        });
        this._watch(this._scale, 'notify::scale-factor', () => this._build());
        this._speed();
        this._build();
    }

    _watch(source, signal, fn) {
        this._signals.push([source, source.connect(signal, fn)]);
    }

    _speed() {
        this._restoreSpeed();
        const ratio = [1, 0.8, 0.6][this._settings.get_int('speed')];
        if (ratio === 1)
            return;
        this._original = this._motion.slow_down_factor;
        this._motion.slow_down_factor = this._original * ratio;
        this._applied = this._motion.slow_down_factor;
    }

    _restoreSpeed() {
        if (this._applied !== undefined && this._motion.slow_down_factor === this._applied)
            this._motion.slow_down_factor = this._original;
        this._applied = undefined;
    }

    _destroyBar() {
        if (this._pad)
            this._togglePad();
        this._dock?.destroy();
        this._dock = null;
        this._stopHide();
        this._tab?.destroy();
        this._tab = null;
        this._strut?.destroy();
        this._strut = null;
        this._pressed = false;
        const frame = this._frame;
        this._frame = this._tint = null;
        this._bar = this._handle = this._overview = null;
        frame?.destroy();
    }

    _updateBlur() {
        if (!this._frame)
            return;
        const radius = this._settings.get_int('blur-radius') * this._scale.scale_factor;
        const effect = this._frame.get_effect('lt-blur');
        if (!radius) {
            if (effect)
                this._frame.remove_effect(effect);
            this._tint.opacity = 255;
            return;
        }
        if (effect) {
            effect.radius = radius;
        } else {
            this._frame.add_effect_with_name('lt-blur', new Shell.BlurEffect({
                mode: Shell.BlurMode.BACKGROUND, brightness: 1, radius,
            }));
        }
        this._tint.opacity = Math.round(255 * this._settings.get_int('tint-opacity') / 100);
        this._frame.queue_redraw();
    }

    _build() {
        this._close();
        this._cancel();
        this._destroyBar();
        const compact = this._settings.get_boolean('compact') && !Main.overview.visible;
        const frame = new St.Widget({layout_manager: new Clutter.BinLayout(), reactive: true,
            style_class: 'popup-menu-content lt-frame', style: 'background-color: transparent;'});
        this._frame = frame;
        this._tint = new St.Widget({style_class: 'popup-menu-content lt-tint',
            x_expand: true, y_expand: true});
        frame.add_child(this._tint);
        this._updateBlur();
        const bar = new St.BoxLayout({style_class: 'lt-bar', reactive: true,
            x_expand: true, y_expand: true});
        frame.add_child(bar);
        this._bar = bar;
        const size = [48, 56, 64][this._settings.get_int('size')] * this._scale.scale_factor;
        this._size = size;
        this._keys = [];
        const side = key => {
            const id = this._settings.get_string(key);
            if (compact || id === 'overview' || id === 'none' || !Object.hasOwn(actions, id))
                return;
            const [title, symbol] = actions[id];
            const keycap = button(title, icon(symbol), () => this._run(id));
            keycap.set_size(size, size);
            this._keys.push(keycap);
            bar.add_child(keycap);
        };
        side('leading');
        if (!compact)
            this._dock = new Dock(bar, this._settings, size);
        if (!compact) {
            const [title, symbol] = actions.overview;
            this._overview = button(title, icon(symbol), () => this._run('overview'));
            this._overview.set_size(size, size);
            bar.add_child(this._overview);
        }
        const handle = new St.Button({style_class: 'lt-handle', can_focus: true,
            accessible_name: 'Tablet tools', child: new St.Widget({style_class: 'lt-line',
                x_align: center, y_align: center})});
        handle.child.set_pivot_point(0.5, 0.5);
        handle.connect('notify::pressed', () => {
            if (this._stroke || !this._animateHandle())
                return;
            if (handle.pressed)
                this._shapeLine('press');
            else
                this._resetLine(true);
        });
        handle.connect('touch-event', (_actor, event) => this._touch(event));
        handle.connect('clicked', () => this._open());
        bar.add_child(handle);
        this._handle = handle;
        side('trailing');
        this._mode = this._settings.get_int('hide-mode');
        const auto = !compact && this._mode !== 0;
        if (auto) {
            this._tab = button('Show dock', new St.Widget({style_class: 'lt-line',
                x_align: center, y_align: center}), () => this._scheduleHide(), 'lt-tab');
            this._tab.child.set_pivot_point(0.5, 0.5);
            this._tab.hide();
            Main.layoutManager.addChrome(this._tab);
            frame.connect('captured-event', (_, event) => {
                switch (event.type()) {
                case Clutter.EventType.TOUCH_BEGIN:
                case Clutter.EventType.BUTTON_PRESS:
                    this._pressed = true;
                    this._stopHide();
                    break;
                case Clutter.EventType.TOUCH_END:
                case Clutter.EventType.TOUCH_CANCEL:
                case Clutter.EventType.BUTTON_RELEASE:
                case Clutter.EventType.KEY_RELEASE:
                    this._pressed = false;
                    this._scheduleHide();
                    break;
                }
                return Clutter.EVENT_PROPAGATE;
            });
        }
        // Hidden chrome can still reserve its last allocation. Use one
        // non-interactive spacer that follows the visible dock or reveal tab.
        this._strut = new St.Widget({reactive: false});
        Main.layoutManager.addChrome(this._strut, {affectsStruts: true});
        Main.layoutManager.addChrome(frame);
        this._position();
    }

    _stopHide() {
        if (this._hideId)
            GLib.Source.remove(this._hideId);
        this._hideId = 0;
    }

    _trackWindow(win) {
        if (win.is_override_redirect() || this._trackedWindows.has(win) ||
            win.get_window_type() !== Meta.WindowType.NORMAL)
            return;
        const ids = ['position-changed', 'size-changed', 'workspace-changed', 'notify::minimized']
            .map(signal => win.connect(signal, () => this._queueWindows()));
        ids.push(win.connect('unmanaged', () => {
            this._untrackWindow(win);
            this._queueWindows();
        }));
        this._trackedWindows.set(win, ids);
        this._queueWindows();
    }

    _untrackWindow(win) {
        for (const id of this._trackedWindows.get(win))
            win.disconnect(id);
        this._trackedWindows.delete(win);
    }

    _queueWindows() {
        if (this._windowIdle)
            return;
        this._windowIdle = GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
            this._windowIdle = 0;
            this._syncWindows();
            return GLib.SOURCE_REMOVE;
        });
    }

    _syncWindows() {
        const monitor = Main.layoutManager.primaryMonitor;
        if (!this._available || !monitor || Main.overview.visible || !this._strut)
            return;
        const workspace = global.workspace_manager.get_active_workspace();
        const top = Main.layoutManager.getWorkAreaForMonitor(monitor.index).y;
        let occupied = false;
        for (const win of this._trackedWindows.keys()) {
            if (win.skip_taskbar || win.minimized || win.is_fullscreen() ||
                !win.located_on_workspace(workspace) || !win.showing_on_its_workspace())
                continue;
            const rect = win.get_frame_rect();
            if (!meetsDock(rect, this._edge))
                continue;
            occupied = true;
            // Mutter handles maximized and tiled windows via the work area.
            // Floating windows can still be dragged past it. Fit on drop.
            if (win === this._dragged || win.get_monitor() !== monitor.index ||
                maximized(win) || win.maximized_vertically || !win.allows_move())
                continue;
            const fit = fitAboveDock(rect, top, this._strut.y, win.allows_resize());
            if (fit && fit.height !== rect.height)
                win.move_resize_frame(false, rect.x, fit.y, rect.width, fit.height);
            else if (fit)
                win.move_frame(false, rect.x, fit.y);
        }
        if (this._mode !== 2 || !this._tab || this._pressed)
            return;
        if (!occupied) {
            this._stopHide();
            if (this._tab.visible)
                this._setCollapsed(false);
        } else if (!this._tab.visible && !this._hideId) {
            this._startHide();
        }
    }

    _setCollapsed(collapsed) {
        const {x, y, width, height} = this._edge;
        const bottom = y + height;
        const reserved = collapsed ? this._tab.height : height;
        this._strut.set_position(x, bottom - reserved);
        this._strut.set_size(width, reserved);
        this._frame.visible = this._available && !collapsed;
        if (this._tab)
            this._tab.visible = this._available && collapsed;
        this._queueWindows();
    }

    _scheduleHide() {
        this._stopHide();
        if (!this._tab || !this._available)
            return;
        this._setCollapsed(false);
        if (!Main.overview.visible && this._mode === 1)
            this._startHide();
    }

    _startHide() {
        this._hideId = GLib.timeout_add(GLib.PRIORITY_DEFAULT,
            this._settings.get_int('hide-delay') * 1000, () => {
                if (this._pressed || this._stroke || this._overlay || this._pad || this._dock?.menu?.isOpen)
                    return GLib.SOURCE_CONTINUE;
                this._hideId = 0;
                this._setCollapsed(true);
                if (this._animateHandle()) {
                    const line = this._tab.child;
                    line.scale_x = 0.5;
                    line.translation_y = 6 * this._scale.scale_factor;
                    line.ease({scale_x: 1, translation_y: 0, duration: 180,
                        mode: Clutter.AnimationMode.EASE_OUT_CUBIC});
                }
                return GLib.SOURCE_REMOVE;
            });
    }

    _syncDash(replace) {
        // Keep the native Show Apps toggle and its page transitions intact.
        // Only restore visibility when this extension hid the dash.
        if (replace && !this._hiddenDash && Main.overview.dash.visible) {
            this._hiddenDash = Main.overview.dash;
            this._hiddenDash.hide();
        } else if (!replace && this._hiddenDash) {
            this._hiddenDash.show();
            this._hiddenDash = null;
        }
    }

    _position() {
        if (!this._bar)
            return;
        this._close();
        this._cancel();
        this._dock?.close();
        if (this._pad)
            this._togglePad();
        const monitor = Main.layoutManager.primaryMonitor;
        this._stopHide();
        this._tab?.hide();
        this._pressed = false;
        const overview = Main.overview.visible;
        this._available = !!monitor && !Main.sessionMode.isLocked && !Main.keyboard.visible &&
            (overview || !monitor.inFullscreen || !this._settings.get_boolean('hide-fullscreen'));
        this._syncDash(overview && this._available);
        this._frame.visible = this._available;
        if (!monitor)
            return;
        const size = this._size;
        const scale = this._scale.scale_factor;
        const width = this._dock ? monitor.width : 2 * size;
        const height = size + 8 * scale;
        const narrow = width < 8 * size;
        for (const key of this._keys)
            key.visible = !narrow;
        const handleWidth = narrow && this._dock ? size : 2 * size;
        this._handle.set_size(handleWidth, size);
        this._frame.set_size(width, height);
        this._frame.set_position(...placement(monitor, width, height,
            this._settings.get_int('placement'), this._dock ? 0 : 16 * scale));
        const reserved = height + (this._dock ? 0 : 16 * scale);
        this._edge = {x: monitor.x, y: monitor.y + monitor.height - reserved,
            width: monitor.width, height: reserved};
        if (this._tab) {
            this._tab.set_size(2 * size, 28 * scale);
            this._tab.set_position(...placement(monitor, 2 * size, 28 * scale,
                this._settings.get_int('placement'), 0));
        }
        this._setCollapsed(false);
        if (this._tab && this._available && !overview && this._mode === 1)
            this._startHide();
        this._dock?.resize(width - handleWidth - size - (narrow ? 0 : this._keys.length * size));
    }

    _animateHandle() {
        return this._motion.enable_animations && this._settings.get_boolean('animate-handle');
    }

    _shapeLine(state) {
        const line = this._handle.child;
        const wide = this._handle.width > this._size;
        const stretch = state === 'far-up' ? 1.52 : state === 'press' ? 1.13 : 1.32;
        line.ease({
            scale_x: wide ? stretch : 1,
            scale_y: state === 'press' ? 1.28 : state === 'far-up' ? 2 : 1.65,
            duration: 105,
            mode: Clutter.AnimationMode.EASE_OUT_CUBIC,
        });
    }

    _resetLine(animate) {
        if (this._holdId) {
            GLib.Source.remove(this._holdId);
            this._holdId = 0;
        }
        const line = this._handle?.child;
        if (!line)
            return;
        line.remove_all_transitions();
        const rest = {scale_x: 1, scale_y: 1, translation_x: 0, translation_y: 0};
        if (animate && this._animateHandle())
            line.ease({...rest, duration: 230, mode: Clutter.AnimationMode.EASE_OUT_BACK});
        else
            line.set(rest);
    }

    _cancel() {
        const tracking = !!this._stroke;
        this._stroke = null;
        this._handle?.remove_style_pseudo_class('tracking');
        if (tracking)
            this._resetLine(true);
    }

    _trackLine(dx, dy, elapsed) {
        const s = this._stroke;
        const scale = this._scale.scale_factor;
        const line = this._handle.child;
        // Move only the painted line. The touch target stays fixed.
        const room = Math.max(0, (this._handle.width - 60 * scale) / 2);
        line.translation_x = Math.min(13 * scale, room) * Math.tanh(dx / s.threshold);
        line.translation_y = 12 * scale * Math.tanh(dy / s.threshold);
        const key = gesture(dx, dy, elapsed, s.threshold, s.excursion);
        const state = key && key !== 'tap' && this._settings.get_string(key) !== 'none'
            ? key : 'press';
        if (s.state !== state) {
            s.state = state;
            this._shapeLine(state);
        }
    }

    _touch(event) {
        const type = event.type();
        if (type === Clutter.EventType.TOUCH_CANCEL) {
            this._cancel();
            return Clutter.EVENT_STOP;
        }
        const sequence = event.get_event_sequence();
        if (!sequence)
            return Clutter.EVENT_PROPAGATE;
        const slot = sequence.get_slot();
        const [x, y] = event.get_coords();
        if (type === Clutter.EventType.TOUCH_BEGIN) {
            if (this._stroke) {
                this._cancel();
                return Clutter.EVENT_STOP;
            }
            this._stroke = {x, y, slot, start: event.get_time(), excursion: 0,
                threshold: this._settings.get_int('threshold'), animate: this._animateHandle()};
            this._handle.add_style_pseudo_class('tracking');
            if (this._stroke.animate) {
                this._handle.child.remove_all_transitions();
                this._trackLine(0, 0, 0);
                this._holdId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, HOLD_MS, () => {
                    this._holdId = 0;
                    if (this._stroke?.excursion <= 12)
                        this._trackLine(0, 0, HOLD_MS);
                    return GLib.SOURCE_REMOVE;
                });
            }
            return Clutter.EVENT_STOP;
        }
        const s = this._stroke;
        if (!s || s.slot !== slot)
            return Clutter.EVENT_STOP;
        const dx = (x - s.x) / this._scale.scale_factor;
        const dy = (y - s.y) / this._scale.scale_factor;
        s.excursion = Math.max(s.excursion, Math.abs(dx), Math.abs(dy));
        const elapsed = (event.get_time() - s.start) >>> 0;
        if (type === Clutter.EventType.TOUCH_UPDATE && s.animate)
            this._trackLine(dx, dy, elapsed);
        if (type === Clutter.EventType.TOUCH_END) {
            this._cancel();
            const key = gesture(dx, dy, elapsed, s.threshold, s.excursion);
            if (key === 'tap')
                this._open();
            else if (key)
                this._run(this._settings.get_string(key));
        }
        return Clutter.EVENT_STOP;
    }

    _windows() {
        return global.display.get_tab_list(Meta.TabList.NORMAL_ALL, null)
            .filter(w => !w.skip_taskbar && !w.is_override_redirect());
    }

    _run(id, win = global.display.focus_window) {
        this._close();
        if (Main.sessionMode.isLocked)
            return;
        const workspace = global.workspace_manager.get_active_workspace();
        switch (id) {
        case 'overview':
            if (Main.overview.visible && Main.overview.dash.showAppsButton.checked)
                Main.overview.dash.showAppsButton.checked = false;
            else
                Main.overview.toggle();
            break;
        case 'apps':
            if (Main.overview.visible) {
                const toggle = Main.overview.dash.showAppsButton;
                toggle.checked = !toggle.checked;
            } else {
                Main.overview.showApps();
            }
            break;
        case 'switch': {
            const other = this._windows().find(w => w !== win);
            if (other)
                Main.activateWindow(other);
            else
                Main.overview.show();
            break;
        }
        case 'next':
        case 'previous': {
            const delta = id === 'next' ? 1 : -1;
            const index = workspace.index() + delta;
            if (index >= 0 && index < global.workspace_manager.n_workspaces)
                global.workspace_manager.get_workspace_by_index(index).activate(global.get_current_time());
            break;
        }
        case 'desktop': {
            const visible = this._windows().filter(w => w.located_on_workspace(workspace));
            const restore = visible.filter(w => w.minimized && this._hidden?.has(w));
            if (restore.length) {
                for (const w of restore.reverse()) {
                    w.unminimize();
                    this._hidden.delete(w);
                }
            } else {
                this._hidden ??= new WeakSet();
                for (const w of visible.filter(w => !w.minimized && w.can_minimize())) {
                    this._hidden.add(w);
                    w.minimize();
                }
            }
            break;
        }
        case 'back': {
            const seat = global.stage.context.get_backend().get_default_seat();
            this._keysDevice ??= seat.create_virtual_device(Clutter.InputDeviceType.KEYBOARD_DEVICE);
            for (const state of [Clutter.KeyState.PRESSED, Clutter.KeyState.RELEASED])
                this._keysDevice.notify_keyval(global.get_current_time() * 1000, Clutter.KEY_Back, state);
            break;
        }
        case 'touchpad': this._togglePad(); break;
        case 'minimize':
            if (win?.can_minimize?.())
                win.minimize();
            break;
        case 'maximize':
            if (win?.can_maximize?.()) {
                const method = maximized(win) ? 'unmaximize' : 'maximize';
                if (win[method].length === 0)
                    win[method]();
                else
                    win[method](Meta.MaximizeFlags.BOTH);
            }
            break;
        case 'calendar': Main.panel.toggleCalendar(); break;
        case 'quick': Main.panel.toggleQuickSettings(); break;
        case 'capture': {
            const shot = Main.screenshotUI?.open?.();
            if (shot?.catch)
                shot.catch(logError);
            break;
        }
        case 'prefs': this.openPreferences(); break;
        case 'keyboard':
            if (Main.keyboard.keyboardActor)
                Main.keyboard.open(Main.layoutManager.primaryIndex);
            else
                Main.notify('Lapis Touch', 'Enable Screen Keyboard in Accessibility → Typing.');
            break;
        case 'control': {
            const app = Shell.AppSystem.get_default().lookup_app('page.lapis.Control.desktop');
            if (app)
                app.activate();
            else
                Main.notify('Lapis Touch', 'Install lapis-utils for Control Center.');
            break;
        }
        case 'rotation':
        case 'quiet': {
            const [settings, key] = this._toggleTarget(id);
            if (settings?.is_writable(key))
                settings.set_boolean(key, !settings.get_boolean(key));
            break;
        }
        }
    }

    _toggleTarget(id) {
        const [schema, key] = id === 'rotation'
            ? ['org.gnome.settings-daemon.peripherals.touchscreen', 'orientation-lock']
            : ['org.gnome.desktop.notifications', 'show-banners'];
        const found = Gio.SettingsSchemaSource.get_default().lookup(schema, true);
        return [found?.has_key(key) ? new Gio.Settings({settings_schema: found}) : null, key];
    }

    _togglePad() {
        if (this._pad) {
            this._pad.destroy();
            this._pad = null;
            this._pointer = null;
            return;
        }
        const seat = global.stage.context.get_backend().get_default_seat();
        this._pointer = seat.create_virtual_device(Clutter.InputDeviceType.POINTER_DEVICE);
        const pad = new St.BoxLayout({style_class: 'popup-menu-content lt-sheet', orientation: column, reactive: true});
        this._pad = pad;
        const surface = new St.Widget({style_class: 'button lt-surface', reactive: true});
        const click = which => {
            for (const state of [Clutter.ButtonState.PRESSED, Clutter.ButtonState.RELEASED])
                this._pointer.notify_button(global.get_current_time() * 1000, which, state);
        };
        let last = null;
        surface.connect('touch-event', (_, event) => {
            const [x, y] = event.get_coords();
            const type = event.type();
            if (type === Clutter.EventType.TOUCH_BEGIN) {
                last = last ? null : {x, y, travel: 0};
            } else if (type === Clutter.EventType.TOUCH_UPDATE && last) {
                last.travel += Math.hypot(x - last.x, y - last.y);
                this._pointer.notify_relative_motion(event.get_time() * 1000, x - last.x, y - last.y);
                last.x = x;
                last.y = y;
            } else {
                if (last && type === Clutter.EventType.TOUCH_END && last.travel < 10)
                    click(1);
                last = null;
            }
            return Clutter.EVENT_STOP;
        });
        pad.add_child(surface);
        const controls = new St.BoxLayout({style_class: 'lt-row'});
        for (const [name, fn] of [['Left', () => click(1)], ['Right', () => click(3)], ['Close', () => this._togglePad()]]) {
            const key = button(name, new St.Label({text: name}), fn);
            key.x_expand = true;
            controls.add_child(key);
        }
        pad.add_child(controls);
        Main.layoutManager.addTopChrome(pad);
        const [, , width, height] = pad.get_preferred_size();
        const rect = Main.layoutManager.primaryMonitor;
        pad.set_position(...placement(rect, width, height, this._settings.get_int('placement'),
            this._bar.height + 12 * this._scale.scale_factor));
    }

    _open() {
        if (this._overlay || !this._frame.visible || Main.sessionMode.isLocked)
            return;
        const win = global.display.focus_window;
        const overlay = new St.Widget({reactive: true, can_focus: true});
        overlay.set_size(global.stage.width, global.stage.height);
        this._overlay = overlay;
        Main.layoutManager.addTopChrome(overlay);
        const outside = new St.Button({style_class: 'lt-shade', accessible_name: 'Dismiss'});
        outside.set_size(global.stage.width, global.stage.height);
        outside.connect('clicked', () => this._close());
        overlay.add_child(outside);
        const sheet = new St.BoxLayout({orientation: column, style_class: 'popup-menu-content lt-sheet', reactive: true});
        overlay.add_child(sheet);
        const header = new St.BoxLayout({style_class: 'lt-header'});
        header.add_child(new St.Label({text: 'Tablet tools', x_expand: true, y_align: center}));
        header.add_child(button('Customize', icon('emblem-system'), () => this._run('prefs')));
        const dismiss = button('Dismiss', icon('window-close'), () => this._close());
        header.add_child(dismiss);
        sheet.add_child(header);
        if (this._settings.get_boolean('recent')) {
            const recent = new St.BoxLayout({style_class: 'lt-row'});
            const tracker = Shell.WindowTracker.get_default();
            for (const w of this._windows().slice(0, 5)) {
                const app = tracker.get_window_app(w);
                if (!app)
                    continue;
                const face = app.create_icon_texture?.(32) ??
                    new St.Icon({gicon: app.get_icon(), icon_size: 32});
                const b = button(app.get_name(), face, () => {
                    this._close();
                    if (w.get_workspace())
                        Main.activateWindow(w);
                });
                b.x_expand = true;
                if (w === win)
                    b.add_style_pseudo_class('checked');
                recent.add_child(b);
            }
            if (recent.get_n_children())
                sheet.add_child(recent);
            else
                recent.destroy();
        }

        const rows = [
            ['overview', 'apps', 'keyboard'],
            ['desktop', 'back', 'touchpad'],
            ['minimize', 'maximize', 'capture'],
            ['rotation', 'quiet', 'calendar'],
            ['previous', 'quick', 'next'],
        ];
        if (Shell.AppSystem.get_default().lookup_app('page.lapis.Control.desktop'))
            header.insert_child_at_index(button('Lapis Control Center', icon('preferences-desktop-display'),
                () => this._run('control')), 1);
        for (const ids of rows) {
            const row = new St.BoxLayout({style_class: 'lt-row'});
            sheet.add_child(row);
            for (const id of ids) {
                let [label, symbol] = actions[id];
                let checked = false;
                let enabled = true;
                if (id === 'maximize' && maximized(win))
                    [label, symbol] = ['Restore', 'window-restore'];
                if (id === 'rotation' || id === 'quiet') {
                    const [settings, key] = this._toggleTarget(id);
                    enabled = settings?.is_writable(key) ?? false;
                    checked = enabled && settings.get_boolean(key) === (id === 'rotation');
                }
                if (id === 'minimize')
                    enabled = !!win?.can_minimize?.();
                if (id === 'maximize')
                    enabled = !!win?.can_maximize?.();
                const stack = new St.BoxLayout({orientation: column, style_class: 'lt-stack'});
                stack.add_child(icon(symbol));
                stack.add_child(new St.Label({text: label, x_align: center}));
                const b = button(label, stack, () => this._run(id, win), 'lt-tile');
                b.reactive = b.can_focus = enabled;
                if (!enabled)
                    b.opacity = 95;
                if (checked)
                    b.add_style_pseudo_class('checked');
                row.add_child(b);
            }
        }
        overlay.connect('key-press-event', (_actor, event) => {
            if (event.get_key_symbol() !== Clutter.KEY_Escape)
                return Clutter.EVENT_PROPAGATE;
            this._close();
            return Clutter.EVENT_STOP;
        });
        const rect = Main.layoutManager.getWorkAreaForMonitor(Main.layoutManager.primaryIndex);
        const [, , width, height] = sheet.get_preferred_size();
        const factor = Math.min(1, (rect.width - 16) / Math.max(width, 1),
            (rect.height - 16) / Math.max(height, 1));
        sheet.set_scale(factor, factor);
        sheet.set_position(...placement(rect, width * factor, height * factor,
            this._settings.get_int('placement'), 16 * this._scale.scale_factor));
        // Clutter.Grab on Shell 51 has dismiss/is_revoked, not get_seat_state.
        let grab = null;
        try {
            grab = Main.pushModal(overlay);
        } catch (error) {
            logError(error);
        }
        if (!grab || grab.is_revoked?.()) {
            overlay.destroy();
            this._overlay = null;
            return;
        }
        this._grab = grab;
        dismiss.grab_key_focus();
    }

    _close() {
        const grab = this._grab;
        this._grab = null;
        if (grab) {
            try {
                Main.popModal(grab);
            } catch (error) {
                if (typeof grab.dismiss === 'function')
                    grab.dismiss();
                else
                    logError(error);
            }
        }
        this._overlay?.destroy();
        this._overlay = null;
    }

    disable() {
        for (const [source, id] of this._signals)
            source.disconnect(id);
        this._signals = [];
        for (const win of this._trackedWindows.keys())
            this._untrackWindow(win);
        this._dragged = null;
        if (this._windowIdle)
            GLib.Source.remove(this._windowIdle);
        this._windowIdle = 0;
        this._close();
        this._cancel();
        this._destroyBar();
        this._syncDash(false);
        this._restoreSpeed();
        this._keysDevice = this._hidden = null;
        this._settings = this._scale = this._motion = null;
    }
}
