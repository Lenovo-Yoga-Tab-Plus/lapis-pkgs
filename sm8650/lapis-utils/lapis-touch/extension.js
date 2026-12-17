// SPDX-License-Identifier: GPL-2.0-only
import Clutter from 'gi://Clutter';
import GLib from 'gi://GLib';
import Gio from 'gi://Gio';
import Meta from 'gi://Meta';
import Shell from 'gi://Shell';
import St from 'gi://St';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {Tablet} from './tablet.js';
import {Dock} from './dock.js';
import {swipeTarget, actions, gesture, HOLD_MS, placement, meetsDock, fitAboveDock} from './gestures.js';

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
        this._tablet = new Tablet(this._settings, () => this._updateBlur());
        this._tablet.clipboard();
        this._watch(Main.sessionMode, 'updated', () => this._tablet.clipboard());
        this._watch(Shell.WindowTracker.get_default(), 'notify::focus-app', () => {
            if (this._profile() !== this._policy)
                this._build();
            this._tablet.sampleGpu();
        });
        this._watch(global.stage, 'captured-event', (_, event) => {
            if ((event.type() === Clutter.EventType.MOTION || event.type() === Clutter.EventType.PROXIMITY_IN ||
                event.type() === Clutter.EventType.BUTTON_PRESS) && event.get_device_tool?.())
                this._pen = GLib.get_monotonic_time();
            return Clutter.EVENT_PROPAGATE;
        });
        this._watch(this._settings, 'changed', (_s, key) => {
            if (key === 'wallpaper-color')
                this._tablet.wallpaper();
            if (key === 'clipboard-history' || key === 'clip-time')
                this._tablet.clipboard();
            if (key === 'folders') {
                this._dock?.queue();
                return;
            }
            if (key === 'speed')
                this._speed();
            else if (key === 'blur-radius' || key === 'tint-opacity')
                this._updateBlur();
            else
                this._build();
        });
        for (const [source, signal] of [
            [global.display, 'in-fullscreen-changed'], [Main.keyboard, 'visibility-changed'],
            [Main.sessionMode, 'updated'],
        ])
            this._watch(source, signal, () => this._position());
        this._watch(Main.layoutManager, 'monitors-changed', () => this._build());
        this._watch(global.workspace_manager, 'notify::n-workspaces', () => this._position());
        this._trackedWindows = new Map();
        this._watch(global.display, 'window-created', (_display, win) => this._trackWindow(win));
        this._watch(global.workspace_manager, 'active-workspace-changed', () => {
            this._queueWindows();
            this._markSpaces();
        });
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
                if (this._stroke?.tracker && signal === 'showing') {
                    this._syncDash(true);
                    return;
                }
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
            this._closePanel();
        if (this._tapId)
            GLib.Source.remove(this._tapId);
        this._tapId = 0;
        this._trailing = this._battery = this._spaces = null;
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
        const battery = this._tablet.battery;
        const charge = battery?.get_cached_property('Percentage')?.unpack();
        const charging = battery?.get_cached_property('State')?.unpack() === 1;
        if (this._battery) {
            this._battery.text = charge === undefined ? '' : (charging ? '⚡' : '') + Math.round(charge) + '%';
            if (charging && !this._charging && this._motion.enable_animations && this._settings.get_boolean('auto-animate')) {
                this._battery.opacity = 60;
                this._battery.ease({opacity: 255, duration: 650});
            }
            this._charging = charging;
        }
        const adaptive = this._settings.get_boolean('adaptive-blur');
        const low = adaptive && (this._tablet.busy || (!charging && charge <= 20));
        const radius = Math.round(this._settings.get_int('blur-radius') *
            this._scale.scale_factor * (low ? 0.4 : 1));
        const rgb = this._tablet.rgb;
        const saturation = this._settings.get_int('saturation') / 100;
        const tint = rgb ?? [128, 128, 128];
        const gray = tint.reduce((a, b) => a+b) / 3;
        const color = tint.map(v => Math.max(0, Math.min(255, Math.round(gray + (v-gray)*saturation))));
        const alpha = rgb ? 0.65 : Math.abs(1 - saturation) * 0.55;
        const shade = saturation > 1 && !rgb ? 'st-transparentize(-st-accent-color, 0.55)' :
            'rgba(' + color.join(',') + ',' + alpha + ')';
        this._tint.style = 'border-radius: ' + this._settings.get_int('corners') + 'px;' +
            (alpha ? 'background-color: ' + shade + ';' : '');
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

    _profile() {
        const app = Shell.WindowTracker.get_default().focus_app?.get_id();
        const listed = key => this._settings.get_strv(key).includes(app);
        this._reading = this._settings.get_boolean('reading-mode') || listed('reading-apps');
        this._game = this._settings.get_boolean('game-mode');
        this._blocked = listed('protected-apps');
        this._hideApp = listed('hidden-apps') || this._game;
        return [this._reading, this._blocked, this._hideApp].join('/');
    }

    _build() {
        this._policy = this._profile();
        this._tablet.read(this._reading);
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
        const monitor = Main.layoutManager.primaryMonitor;
        const portrait = monitor && monitor.width < monitor.height;
        const option = key => (portrait && this._settings.get_int('portrait-' + key)) ||
            this._settings.get_int(key) + 1;
        this._layout = option('layout') - 1;
        const size = [48, 56, 64][option('size') - 1] * this._scale.scale_factor;
        bar.style = 'padding: ' + this._settings.get_int('padding') + 'px 0;';
        this._size = size;
        this._keys = [];
        this._spaces = new St.BoxLayout({y_align: center});
        const side = key => {
            const id = this._settings.get_string(key);
            if (compact || id === 'overview' || id === 'none' || !Object.hasOwn(actions, id))
                return;
            const [title, symbol] = actions[id];
            const keycap = button(title, icon(symbol), () => this._run(id));
            keycap.set_size(size, size);
            if (key === 'trailing')
                this._trailing = keycap;
            if (this._settings.get_boolean('quick-levels')) {
                let start;
                keycap.connect('touch-event', (_, event) => {
                    const [, y] = event.get_coords();
                    if (event.type() === Clutter.EventType.TOUCH_BEGIN)
                        start = y;
                    if (event.type() === Clutter.EventType.TOUCH_END && start !== undefined) {
                        const dy = (start-y)/this._scale.scale_factor;
                        start = undefined;
                        if (Math.abs(dy) < 16)
                            this._run(id);
                        else if (!this._blocked)
                            this._tablet.adjust(key === 'trailing', Math.sign(dy)*Math.min(25, Math.ceil(Math.abs(dy)/40)*5));
                    }
                    return Clutter.EVENT_STOP;
                });
            }
            this._keys.push(keycap);
            bar.add_child(keycap);
        };
        side('leading');
        if (!compact)
            this._dock = new Dock(bar, this._settings, size, (win, left) => this._tile(win, left), this._blocked);
        bar.add_child(this._spaces);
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
        if (this._settings.get_boolean('battery-indicator')) {
            this._battery = new St.Label({style_class: 'lt-caption', x_align: center,
                y_align: center, translation_y: 14 * this._scale.scale_factor});
            const stack = new St.Widget({layout_manager: new Clutter.BinLayout(), x_align: center, y_align: center});
            frame.add_child(stack);
            stack.add_child(this._battery);
        }
        side('trailing');
        this._mode = this._reading ? 1 : this._settings.get_int('hide-mode');
        frame.connect('captured-event', (_, event) => {
            if (event.type() === Clutter.EventType.TOUCH_BEGIN && this._settings.get_boolean('stylus-guard') &&
                GLib.get_monotonic_time() - (this._pen ?? 0) < 500000)
                return Clutter.EVENT_STOP;
            return Clutter.EVENT_PROPAGATE;
        });
        const auto = !compact && this._mode !== 0;
        if (auto) {
            this._tab = button('Show dock', new St.Widget({style_class: 'lt-line',
                x_align: center, y_align: center}), () => this._scheduleHide(), 'lt-tab');
            this._tab.child.set_pivot_point(0.5, 0.5);
            this._tab.connect('touch-event', (_, event) => {
                if (event.type() === Clutter.EventType.TOUCH_END)
                    this._scheduleHide();
                return Clutter.EVENT_STOP;
            });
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
        const reveal = !this._frame.visible;
        if (collapsed && this._frame.visible && this._motion.enable_animations &&
            this._settings.get_boolean('auto-animate') && !this._sliding) {
            this._sliding = true;
            const frame = this._frame;
            frame.ease({translation_y: height, duration: 135, mode: Clutter.AnimationMode.EASE_IN_CUBIC,
                onStopped: finished => {
                    this._sliding = false;
                    if (finished && frame === this._frame && this._tab?.visible) {
                        frame.hide();
                        frame.translation_y = 0;
                    }
                }});
        } else {
            if (!collapsed && this._sliding) {
                this._frame.remove_all_transitions();
                this._frame.translation_y = 0;
            }
            this._frame.visible = this._available && !collapsed;
        }
        if (reveal && this._frame.visible && this._motion.enable_animations &&
            this._settings.get_boolean('auto-animate')) {
            this._frame.translation_y = height;
            this._frame.ease({translation_y: 0, duration: 180, mode: Clutter.AnimationMode.EASE_OUT_CUBIC});
        }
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

    _sendKeys(...keys) {
        const seat = global.stage.context.get_backend().get_default_seat();
        this._keysDevice ??= seat.create_virtual_device(Clutter.InputDeviceType.KEYBOARD_DEVICE);
        for (const state of [Clutter.KeyState.PRESSED, Clutter.KeyState.RELEASED]) {
            for (const key of keys)
                this._keysDevice.notify_keyval(GLib.get_monotonic_time(), key, state);
            keys.reverse();
        }
    }

    _tile(win, left) {
        if (!win?.get_workspace() || !win.allows_resize())
            return;
        Main.activateWindow(win);
        if (this._tileId)
            GLib.Source.remove(this._tileId);
        this._tileId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 250, () => {
            this._tileId = 0;
            if (!Main.sessionMode.isLocked && global.display.focus_window === win)
                this._sendKeys(Clutter.KEY_Super_L, left ? Clutter.KEY_Left : Clutter.KEY_Right);
            return GLib.SOURCE_REMOVE;
        });
    }

    _markSpaces() {
        const active = global.workspace_manager.get_active_workspace_index();
        this._spaces?.get_children().forEach((key, i) => { key.checked = i === active; });
    }

    _position() {
        if (!this._bar)
            return;
        this._close();
        this._cancel();
        this._dock?.close();
        this._dock?.cancelDrag();
        if (this._pad)
            this._closePanel();
        const monitor = Main.layoutManager.primaryMonitor;
        this._stopHide();
        this._tab?.hide();
        this._pressed = false;
        const overview = Main.overview.visible;
        this._available = !!monitor && !Main.sessionMode.isLocked && !Main.keyboard.visible &&
            (overview || !monitor.inFullscreen || !this._settings.get_boolean('hide-fullscreen'));
        this._available &&= overview || !this._hideApp;
        this._syncDash(overview && this._available);
        this._frame.remove_all_transitions();
        this._frame.translation_y = 0;
        this._frame.visible = this._available;
        if (!monitor || !this._available) {
            this._strut.set_size(0, 0);
            return;
        }
        const size = this._size;
        const scale = this._scale.scale_factor;
        const width = this._dock ? Math.min(monitor.width,
            Math.max(8 * size, Math.round(monitor.width * [1, 0.86, 0.66][this._layout]))) : 2 * size;
        const height = size + 2 * this._settings.get_int('padding') * scale;
        const radius = this._settings.get_int('corners');
        this._frame.style = 'background-color: transparent; border-radius: ' + radius + 'px;';
        this._updateBlur();
        const gap = width === monitor.width ? 0 : 12 * scale;
        const narrow = width < 8 * size;
        for (const key of this._keys)
            key.visible = !narrow;
        const handleWidth = narrow && this._dock ? size : 2 * size;
        this._handle.set_size(handleWidth, size);
        const color = ['-st-accent-color', 'white', 'black', '#3584e4', '#ff6868'][this._settings.get_int('handle-color')];
        const length = Math.min(handleWidth / scale - 6, this._settings.get_int('handle-width'));
        this._handle.child.style = 'width: ' + length + 'px; height: ' +
            this._settings.get_int('handle-height') + 'px; background-color: ' + color + ';';
        if (this._tab)
            this._tab.child.style = this._handle.child.style;
        this._spaces.destroy_all_children();
        const manager = global.workspace_manager;
        let room = width - handleWidth - size - (narrow ? 0 : this._keys.length * size);
        const spaceWidth = 36 * scale;
        if (this._dock && this._settings.get_boolean('workspace-dots') &&
            room - manager.n_workspaces * spaceWidth >= 4 * size) {
            for (let i = 0; i < manager.n_workspaces; i++) {
                const key = button('Workspace ' + (i+1), new St.Label({text: String(i+1)}),
                    () => manager.get_workspace_by_index(i)?.activate(global.get_current_time()), 'lt-space');
                key.set_size(spaceWidth, spaceWidth);
                this._spaces.add_child(key);
                room -= spaceWidth;
            }
            this._markSpaces();
        }
        if (this._battery)
            this._battery.get_parent().translation_x = (width - handleWidth) / 2 -
                (narrow || !this._trailing ? 0 : size);
        this._frame.set_size(width, height);
        this._frame.set_position(...placement(monitor, width, height,
            this._settings.get_int('placement'), gap));
        const reserved = height + (gap);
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
        this._dock?.resize(room);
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
        const tracker = this._stroke?.tracker;
        if (tracker) {
            this._stroke.tracker = null;
            Main.overview._gestureEnd(tracker, 150, 0);
        }
        this._hint?.hide();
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
            if (this._settings.get_boolean('hints') && !s.tracker) {
                this._hint?.hide();
                if (state !== 'press') {
                    const action = this._settings.get_string(state);
                    const title = action === 'switch' && this._windows()[1]
                        ? Shell.WindowTracker.get_default().get_window_app(this._windows()[1] ?? global.display.focus_window)?.get_name()
                        : null;
                    if (!this._hint) {
                        this._hint = new St.Label({style_class: 'popup-menu-content lt-sheet'});
                        Main.layoutManager.addTopChrome(this._hint);
                    }
                    this._hint.text = title ?? actions[action]?.[0] ?? '';
                    this._hint.show();
                    const [, , w, h] = this._hint.get_preferred_size();
                    const m = Main.layoutManager.primaryMonitor;
                    this._hint.set_position(Math.max(m.x, Math.min(m.x+m.width-w, s.x-w/2)), this._edge.y-h-8);
                }
            }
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
            if (this._tapId) {
                GLib.Source.remove(this._tapId);
                this._tapId = 0;
                this._secondTap = true;
            } else {
                this._secondTap = false;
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
        if (this._blocked && s.excursion > 12) {
            this._cancel();
            return Clutter.EVENT_STOP;
        }
        const overview = Main.overview;
        if (type === Clutter.EventType.TOUCH_UPDATE && s.animate) {
            if (!s.tracker && !overview.visible && !this._settings.get_boolean('compact') &&
                -dy >= 16 && -dy > Math.abs(dx)*1.25 && this._settings.get_boolean('interactive') &&
                this._settings.get_string('up') === 'overview' && this._settings.get_string('far-up') === 'apps' &&
                ['_gestureBegin', '_gestureUpdate', '_gestureEnd'].every(k => typeof overview[k] === 'function')) {
                s.tracker = {confirmSwipe() {}};
                overview._gestureBegin(s.tracker);
            }
            if (s.tracker) {
                const progress = Math.max(0.001, Math.min(2, -dy / (1.65 * s.threshold)));
                s.velocity = (progress - (s.progress ?? 0)) / Math.max(1, elapsed - (s.time ?? 0));
                s.time = elapsed;
                s.progress = progress;
                overview._gestureUpdate(s.tracker, progress);
            }
            this._trackLine(dx, dy, elapsed);
        }
        if (type === Clutter.EventType.TOUCH_END) {
            const tracker = s.tracker;
            s.tracker = null;
            this._cancel();
            const key = gesture(dx, dy, elapsed, s.threshold, s.excursion);
            if (tracker) {
                const goal = swipeTarget(key, s.progress, s.velocity, elapsed - s.time);
                overview._gestureEnd(tracker, 170, goal);
            } else if (key === 'tap') {
                if (this._secondTap) {
                    this._run(this._settings.get_string('double-tap'));
                } else if (!this._blocked && this._settings.get_string('double-tap') !== 'none') {
                    this._tapId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 280, () => {
                        this._tapId = 0;
                        this._open();
                        return GLib.SOURCE_REMOVE;
                    });
                } else {
                    this._open();
                }
            } else if (this._blocked) {
                return Clutter.EVENT_STOP;
            } else if (dy > s.threshold/2 && dy > Math.abs(dx) && this._tab && !overview.visible) {
                this._stopHide();
                this._setCollapsed(true);
            } else if (key)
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
        case 'game':
        case 'read': {
            const key = id === 'game' ? 'game-mode' : 'reading-mode';
            this._settings.set_boolean(key, !this._settings.get_boolean(key));
            break;
        }
        case 'floating':
        case 'clips':
        case 'levels':
            this._panel(id);
            break;
        case 'touchpad': this._panel('touchpad'); break;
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

    _closePanel() {
        if (this._dragLock)
            this._pointer.notify_button(GLib.get_monotonic_time(), 1, Clutter.ButtonState.RELEASED);
        this._dragLock = false;
        this._tablet.onClear = null;
        this._pad?.destroy();
        this._pad = this._pointer = null;
    }

    _panel(id) {
        this._closePanel();
        const panel = new St.BoxLayout({orientation: column, style_class: 'popup-menu-content lt-sheet', reactive: true});
        this._pad = panel;
        const row = () => {
            const box = new St.BoxLayout({style_class: 'lt-row'});
            panel.add_child(box);
            return box;
        };
        const add = (box, name, fn) => {
            const key = button(name, new St.Label({text: name, x_align: center}), fn, 'button lt-tool');
            key.x_expand = true;
            key.x_align = Clutter.ActorAlign.FILL;
            box.add_child(key);
            return key;
        };
        const header = row();
        const grip = new St.Label({text: '⠿  ' + actions[id][0], reactive: true, x_expand: true, y_align: center});
        header.add_child(grip);
        const rect = Main.layoutManager.getWorkAreaForMonitor(Main.layoutManager.primaryIndex);
        let start;
        grip.connect('touch-event', (_, event) => {
            const [x, y] = event.get_coords();
            if (event.type() === Clutter.EventType.TOUCH_BEGIN)
                start = [x-panel.x, y-panel.y];
            if (start && event.type() === Clutter.EventType.TOUCH_UPDATE) {
                panel.set_position(Math.max(rect.x, Math.min(rect.x+rect.width-panel.width*panel.scale_x, x-start[0])),
                    Math.max(rect.y, Math.min(rect.y+rect.height-panel.height*panel.scale_y, y-start[1])));
            }
            return Clutter.EVENT_STOP;
        });
        const scale = this._scale.scale_factor;
        if (id === 'floating') {
            let width = this._settings.get_int('keyboard-width');
            const resize = delta => {
                width = Math.max(40, Math.min(98, width+delta));
                panel.width = Math.round(rect.width*width/100);
                panel.x = Math.max(rect.x, Math.min(panel.x, rect.x+rect.width-panel.width));
            };
            resize(0);
            add(header, '−', () => resize(-6));
            add(header, '+', () => resize(6));
            let shifted = false;
            const letters = [];
            const shift = () => {
                shifted = !shifted;
                for (const key of letters)
                    key.child.text = shifted ? key.accessible_name.toUpperCase() : key.accessible_name;
            };
            for (const keys of ['1234567890', 'qwertyuiop', 'asdfghjkl', 'zxcvbnm,.']) {
                const line = row();
                [...keys].forEach((char, index) => {
                    if (index === 5 && this._settings.get_boolean('split-keyboard'))
                        line.add_child(new St.Widget({width: Math.round(rect.width*0.08)}));
                    const key = add(line, char, () => {
                        const code = char.charCodeAt(0);
                        if (shifted) {
                            this._sendKeys(Clutter.KEY_Shift_L, code);
                            shift();
                        } else {
                            this._sendKeys(code);
                        }
                    });
                    key.height = this._settings.get_int('keyboard-size') * scale;
                    letters.push(key);
                });
            }
            const line = row();
            add(line, '⇧', shift);
            for (const [label, code] of [['←', Clutter.KEY_Left], ['Space', Clutter.KEY_space],
                ['→', Clutter.KEY_Right], ['⌫', Clutter.KEY_BackSpace], ['↵', Clutter.KEY_Return]])
                add(line, label, () => this._sendKeys(code));
        } else if (id === 'clips') {
            this._tablet.onClear = () => this._closePanel();
            add(header, 'Clear', () => this._tablet.clear());
            if (!this._tablet.history.length)
                panel.add_child(new St.Label({text: 'No saved text'}));
            for (const text of this._tablet.history) {
                add(row(), text.replace(/\s+/g, ' ').slice(0, 36), () => {
                    St.Clipboard.get_default().set_text(St.ClipboardType.CLIPBOARD, text);
                    this._closePanel();
                });
            }
        } else if (id === 'levels') {
            for (const volume of [false, true]) {
                const line = row();
                line.add_child(new St.Label({text: volume ? 'Volume' : 'Brightness', y_align: center}));
                for (const delta of [-5, 5])
                    add(line, delta > 0 ? '+5%' : '−5%', () => this._tablet.adjust(volume, delta));
            }
        } else {
            this._surface(panel, row, add);
        }
        add(header, 'Close', () => this._closePanel());
        Main.layoutManager.addTopChrome(panel);
        const [, , w, h] = panel.get_preferred_size();
        const factor = Math.min(1, rect.width/w, rect.height/h);
        panel.set_scale(factor, factor);
        panel.set_position(...placement(rect, w*factor, h*factor, this._settings.get_int('placement'), 12*scale));
    }

    _surface(panel, row, add) {
        const seat = global.stage.context.get_backend().get_default_seat();
        const pointer = seat.create_virtual_device(Clutter.InputDeviceType.POINTER_DEVICE);
        this._pointer = pointer;
        const surface = new St.Widget({style_class: 'button lt-surface', reactive: true});
        panel.add_child(surface);
        const click = which => {
            if (this._dragLock)
                return;
            for (const state of [Clutter.ButtonState.PRESSED, Clutter.ButtonState.RELEASED])
                pointer.notify_button(GLib.get_monotonic_time(), which, state);
        };
        const fingers = new Map();
        let count = 0, travel = 0, distance = 0, zoom = false, scroll = false;
        const span = () => {
            const [a, b] = fingers.values();
            return Math.hypot(a.x-b.x, a.y-b.y);
        };
        surface.connect('touch-event', (_, event) => {
            const [x, y] = event.get_coords();
            const slot = event.get_event_sequence()?.get_slot();
            const last = fingers.get(slot);
            const time = GLib.get_monotonic_time();
            switch (event.type()) {
            case Clutter.EventType.TOUCH_BEGIN:
                if (!fingers.size) {
                    count = travel = 0;
                    zoom = scroll = false;
                }
                fingers.set(slot, {x, y});
                count = Math.max(count, fingers.size);
                if (count === 2)
                    distance = span();
                break;
            case Clutter.EventType.TOUCH_UPDATE:
                if (!last)
                    break;
                fingers.set(slot, {x, y});
                travel += Math.hypot(x-last.x, y-last.y);
                if (count === 1)
                    pointer.notify_relative_motion(time, x-last.x, y-last.y);
                if (count === 2 && fingers.size === 2) {
                    const delta = span() - distance;
                    if (!scroll && Math.abs(delta) >= 25) {
                        this._sendKeys(Clutter.KEY_Control_L, delta > 0 ? Clutter.KEY_plus : Clutter.KEY_minus);
                        distance = span();
                        zoom = true;
                    } else if (!zoom && travel > 35) {
                        scroll = true;
                        pointer.notify_scroll_continuous(time, (last.x-x)/2, (last.y-y)/2, Clutter.ScrollSource.FINGER, 0);
                    }
                }
                break;
            case Clutter.EventType.TOUCH_CANCEL:
                fingers.clear();
                break;
            case Clutter.EventType.TOUCH_END:
                if (fingers.delete(slot) && !fingers.size) {
                    if (travel < 10 && count <= 2)
                        click(count === 2 ? 3 : 1);
                    if (scroll)
                        pointer.notify_scroll_continuous(time, 0, 0, Clutter.ScrollSource.FINGER, 3);
                }
                break;
            }
            return Clutter.EVENT_STOP;
        });
        const line = row();
        add(line, 'Left', () => click(1));
        add(line, 'Right', () => click(3));
        const drag = add(line, 'Drag', () => {
            this._dragLock = !this._dragLock;
            drag.checked = this._dragLock;
            pointer.notify_button(GLib.get_monotonic_time(), 1,
                this._dragLock ? Clutter.ButtonState.PRESSED : Clutter.ButtonState.RELEASED);
        });
    }

    _open() {
        if (this._overlay || !this._frame.visible || Main.sessionMode.isLocked)
            return;
        if (this._pad)
            this._closePanel();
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
            ['floating', 'levels', 'clips'],
            ['game', 'read', 'switch'],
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
                if (id === 'game' || id === 'read')
                    checked = id === 'game' ? this._game : this._reading;
                if (id === 'clips')
                    enabled = this._settings.get_boolean('clipboard-history');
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
        if (this._tileId)
            GLib.Source.remove(this._tileId);
        this._tileId = 0;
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
        this._hint?.destroy();
        this._hint = null;
        this._tablet.destroy();
        this._tablet = null;
        this._keysDevice = this._hidden = null;
        this._settings = this._scale = this._motion = null;
    }
}
