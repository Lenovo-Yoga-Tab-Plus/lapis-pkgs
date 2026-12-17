// SPDX-License-Identifier: GPL-2.0-only
import Clutter from 'gi://Clutter';
import Cogl from 'gi://Cogl';
import GLib from 'gi://GLib';
import Gio from 'gi://Gio';
import Meta from 'gi://Meta';
import Mtk from 'gi://Mtk';
import Shell from 'gi://Shell';
import St from 'gi://St';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {Tablet} from './tablet.js';
import {PanelStrip} from './panel.js';
import {Dock} from './dock.js';
import {DockEdge, dockVisibility, swipeTarget, actions, gesture, HOLD_MS, placement, meetsDock, fitAboveDock} from './gestures.js';
import {TextActions} from './textActions.js';
import {QuickLayout} from './quick.js';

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
        this._text = new TextActions(this._settings, (...keys) => this._sendKeys(...keys));
        this._watch(Main.sessionMode, 'updated', () => this._tablet.clipboard());
        this._watch(Shell.WindowTracker.get_default(), 'notify::focus-app', () => {
            this._text.dismiss();
            if (this._profile() !== this._policy)
                this._build();
        });
        this._watch(global.stage, 'captured-event', (_, event) => {
            this._text.outside(event);
            if ((event.type() === Clutter.EventType.MOTION || event.type() === Clutter.EventType.PROXIMITY_IN ||
                event.type() === Clutter.EventType.BUTTON_PRESS) && event.get_device_tool?.())
                this._pen = GLib.get_monotonic_time();
            return Clutter.EVENT_PROPAGATE;
        });
        this._watch(this._settings, 'changed', (_s, key) => {
            if (key.startsWith('text-actions')) {
                this._syncText();
                return;
            }
            if (key === 'wallpaper-color')
                this._tablet.wallpaper();
            if (key === 'clipboard-history' || key === 'clip-time')
                this._tablet.clipboard();
            if (key === 'folders') {
                this._dock?.queue();
                return;
            }
            if (key === 'qs-known')
                return;
            if (key === 'speed')
                this._speed();
            else if (key?.startsWith('qs-'))
                this._quick?.apply();
            else if (['blur-radius', 'tint-opacity', 'wallpaper-color', 'adaptive-blur', 'saturation'].includes(key))
                this._updateBlur();
            else
                this._build();
        });
        for (const [source, signal] of [
            [global.display, 'in-fullscreen-changed'],
            [Main.sessionMode, 'updated'],
        ])
            this._watch(source, signal, () => this._position());
        this._watch(Main.keyboard, 'visibility-changed', () => this._onKeyboard());
        this._watch(Main.layoutManager, 'monitors-changed', () => this._build());
        this._watch(global.workspace_manager, 'notify::n-workspaces', () => this._position());
        this._trackedWindows = new Map();
        this._icons = new Map();
        this._clips = new Map();
        this._watch(global.display, 'workareas-changed', () => this._queueWindows());
        this._watch(Main.layoutManager.keyboardBox, 'notify::height', () => {
            if (this._strut && !this._placingKeyboard)
                this._positionKeyboard();
            if (Main.keyboard.visible && this._strut)
                this._syncText();
        });
        this._watch(global.display, 'window-created', (_display, win) => this._trackWindow(win));
        this._watch(global.workspace_manager, 'active-workspace-changed', () => {
            this._queueWindows();
            this._markSpaces();
        });
        this._watch(global.display, 'grab-op-begin', (_display, win, op) => {
            this._moving = op === Meta.GrabOp.MOVING || op === Meta.GrabOp.KEYBOARD_MOVING;
            this._dragged = win;
        });
        this._watch(global.display, 'grab-op-end', () => {
            this._dragged = null;
            this._queueWindows();
        });
        for (const actor of global.get_window_actors())
            this._trackWindow(actor.meta_window);
        for (const signal of ['showing', 'hidden']) {
            this._watch(Main.overview, signal, () => {
                if (this._stroke?.tracker && signal === 'showing') {
                    this._syncDash(true);
                    this._syncText();
                    return;
                }
                this._position();
            });
        }
        this._watch(this._scale, 'notify::scale-factor', () => this._build());
        this._speed();
        this._quick = new QuickLayout(this._settings);
        this._quick.attach();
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
        this._panelStrip?.destroy();
        this._panelStrip = this._spaces = null;
        this._dock?.destroy();
        this._dock = null;
        this._stopHide();
        this._tab?.destroy();
        this._tab = null;
        this._strut?.destroy();
        this._strut = null;
        this._pressed = false;
        const frame = this._frame;
        this._background?.disconnectObject(this._backdrop);
        this._background = this._mask = this._backdrop = this._wallpaper = null;
        this._frame = this._tint = null;
        this._bar = this._overview = null;
        frame?.destroy();
    }

    _syncWallpaper() {
        const source = this._background?.backgroundActor;
        const monitor = Main.layoutManager.primaryMonitor;
        if (!source || !monitor || !this._frame)
            return;
        if (this._wallpaper.source !== source)
            this._wallpaper.source = source;
        this._wallpaper.set_size(monitor.width, monitor.height);
        this._wallpaper.set_position(monitor.x - this._frame.x, monitor.y - this._frame.y);
        this._backdrop.set_size(this._frame.width, this._frame.height);
    }

    _roundBackdrop(corners) {
        // CSS rounds a widget's own paint only. Clip the blurred clone after
        // filtering so the blur cannot spread back across the rounded edge.
        if (!Clutter.ShaderEffect?.new_with_snippet)
            return;
        const {width, height} = this._frame;
        const radius = Math.min(corners * this._scale.scale_factor, width / 2, height / 2);
        const key = [width, height, radius].join(',');
        if (this._mask._geometry === key)
            return;
        this._mask.remove_effect_by_name('lt-round');
        if (radius > 0) {
            const snippet = Cogl.Snippet.new(Cogl.SnippetHook.FRAGMENT, null, `
                vec2 size = vec2(${width.toFixed(2)}, ${height.toFixed(2)});
                float r = ${radius.toFixed(2)};
                vec2 corner = abs(cogl_tex_coord0_in.xy - 0.5) * size - size * 0.5 + r;
                float distanceToEdge = length(max(corner, vec2(0.0))) - r;
                cogl_color_out *= 1.0 - smoothstep(-0.5, 0.5, distanceToEdge);
            `);
            this._mask.add_effect_with_name('lt-round', Clutter.ShaderEffect.new_with_snippet(snippet));
        }
        this._mask._geometry = key;
    }

    _updateBlur() {
        if (!this._frame)
            return;
        const corners = this._settings.get_int('corners');
        const requested = this._settings.get_int('blur-radius');
        const battery = this._tablet.battery;
        const charge = battery?.get_cached_property('Percentage')?.unpack();
        const charging = battery?.get_cached_property('State')?.unpack() === 1;
        const low = this._settings.get_boolean('adaptive-blur') && !charging && charge <= 20;
        const radius = requested > 0
            ? Math.max(1, Math.round(requested * this._scale.scale_factor * (low ? 0.4 : 1)))
            : 0;
        // A missing wallpaper must not flash the bar back to solid.
        const enabled = radius > 0 && !!this._background?.backgroundActor;
        if (radius > 0 && !enabled)
            return;
        const effect = this._backdrop.get_effect('lt-blur');
        if (!enabled) {
            if (effect)
                this._backdrop.remove_effect(effect);
            if (this._backdrop.visible)
                this._backdrop.hide();
            // popup-menu-content paints the theme color once transparency is gone.
            const solid = 'border-radius: ' + corners + 'px;';
            if (this._frame.style !== solid)
                this._frame.style = solid;
            if (this._tint.opacity !== 0)
                this._tint.opacity = 0;
            return;
        }
        this._syncWallpaper();
        this._roundBackdrop(corners);
        if (!this._backdrop.visible)
            this._backdrop.show();
        if (!effect) {
            this._backdrop.add_effect_with_name('lt-blur', new Shell.BlurEffect({
                mode: Shell.BlurMode.ACTOR, brightness: 1, radius,
            }));
        } else if (effect.radius !== radius) {
            effect.radius = radius;
        }
        const glass = 'background-color: transparent; border-radius: ' + corners + 'px;';
        if (this._frame.style !== glass)
            this._frame.style = glass;
        const rgb = this._tablet.rgb;
        const saturation = this._settings.get_int('saturation') / 100;
        const tint = rgb ?? [128, 128, 128];
        const gray = tint.reduce((a, b) => a + b) / 3;
        const color = tint.map(v => Math.max(0, Math.min(255, Math.round(gray + (v - gray) * saturation))));
        const shade = rgb ? 'rgb(' + color.join(',') + ')' : 'rgb(20, 20, 22)';
        const style = 'border-radius: ' + corners + 'px; background-color: ' + shade + ';';
        if (this._tint.style !== style)
            this._tint.style = style;
        const opacity = Math.round(255 * this._settings.get_int('tint-opacity') / 100);
        if (this._tint.opacity !== opacity)
            this._tint.opacity = opacity;
    }

    _profile() {
        const app = Shell.WindowTracker.get_default().focus_app?.get_id();
        const listed = key => this._settings.get_strv(key).includes(app);
        this._reading = this._settings.get_boolean('reading-mode') || listed('reading-apps');
        this._game = this._settings.get_boolean('game-mode');
        this._blocked = listed('protected-apps');
        this._hideApp = listed('hidden-apps');
        return [this._reading, this._blocked, this._hideApp, this._game].join('/');
    }

    _build() {
        this._policy = this._profile();
        this._tablet.read(this._reading);
        this._close();
        this._cancel();
        this._destroyBar();
        const frame = new St.Widget({layout_manager: new Clutter.BinLayout(), reactive: true,
            style_class: 'popup-menu-content lt-frame', style: 'background-color: transparent;'});
        this._frame = frame;
        // Isolate blur from app redraws, animations and the taskbar's icons.
        // Only the cropped strip is rendered into the blur effect.
        this._backdrop = new St.Widget({layout_manager: new Clutter.FixedLayout(),
            clip_to_allocation: true, x_expand: true, y_expand: true});
        this._mask = new St.Widget({layout_manager: new Clutter.BinLayout(),
            clip_to_allocation: true, x_expand: true, y_expand: true});
        frame.add_child(this._mask);
        this._mask.add_child(this._backdrop);
        this._wallpaper = new Clutter.Clone();
        this._backdrop.add_child(this._wallpaper);
        this._background = Main.layoutManager._bgManagers?.[Main.layoutManager.primaryIndex];
        this._background?.connectObject('changed', () => {
            this._syncWallpaper();
            this._updateBlur();
        }, this._backdrop);
        this._tint = new St.Widget({style_class: 'popup-menu-content lt-tint',
            x_expand: true, y_expand: true});
        frame.add_child(this._tint);
        const edge = this._side = new DockEdge(this._settings.get_int('bar-edge'));
        const orientation = edge.vertical ? column : Clutter.Orientation.HORIZONTAL;
        const bar = new St.BoxLayout({orientation, style_class: 'lt-bar', reactive: true,
            x_expand: true, y_expand: true});
        frame.add_child(bar);
        this._bar = bar;
        const monitor = Main.layoutManager.primaryMonitor;
        const portrait = monitor && monitor.width < monitor.height;
        const option = key => (portrait && this._settings.get_int('portrait-' + key)) ||
            this._settings.get_int(key) + 1;
        this._layout = option('layout') - 1;
        const size = [48, 56, 64, this._settings.get_int('custom-size')][option('size') - 1] * this._scale.scale_factor;
        const padding = this._settings.get_int('padding') + 'px';
        bar.style = edge.vertical ? 'padding: 0 ' + padding + ';' : 'padding: ' + padding + ' 0;';
        this._size = size;
        this._keys = [];
        this._spaces = new St.BoxLayout({orientation, x_align: center, y_align: center});
        this._panelStrip = new PanelStrip(bar, () => this._position(), edge, size);
        const side = key => {
            const id = this._settings.get_string(key);
            if (id === 'overview' || id === 'none' || !Object.hasOwn(actions, id))
                return;
            const [title, symbol] = actions[id];
            const keycap = button(title, icon(symbol), () => this._run(id));
            keycap.set_size(size, size);
            this._keys.push(keycap);
            bar.add_child(keycap);
        };
        side('leading');
        bar.add_child(this._spaces);
        bar.add_child(this._panelStrip.meters);
        this._dock = new Dock(bar, this._settings, size, (win, left) => this._tile(win, left),
            this._blocked, () => {
                // The popup grabs the release. Finish tracking before it opens.
                this._stroke = null;
                this._pressed = false;
                this._scheduleHide();
            }, () => this._queueIcons(), edge);
        this._panelStrip.attach(bar);
        const [title, symbol] = actions.overview;
        this._overview = button(title, icon(symbol), () => this._run('overview'));
        this._overview.set_size(size, size);
        bar.add_child(this._overview);
        side('trailing');
        bar.connect('button-release-event', (_, event) => {
            if (event.get_button() === 1 && global.stage.get_event_actor(event) === bar)
                this._open();
            return Clutter.EVENT_PROPAGATE;
        });
        frame.connect('captured-event', (_, event) => {
            const type = event.type();
            if (type === Clutter.EventType.TOUCH_BEGIN || type === Clutter.EventType.BUTTON_PRESS) {
                this._pressed = true;
                this._stopHide();
            } else if ([Clutter.EventType.TOUCH_END, Clutter.EventType.TOUCH_CANCEL,
                Clutter.EventType.BUTTON_RELEASE, Clutter.EventType.KEY_RELEASE].includes(type)) {
                this._pressed = false;
                this._scheduleHide();
            }
            if ([Clutter.EventType.TOUCH_BEGIN, Clutter.EventType.TOUCH_UPDATE,
                Clutter.EventType.TOUCH_END, Clutter.EventType.TOUCH_CANCEL].includes(type))
                return this._touch(event);
            return Clutter.EVENT_PROPAGATE;
        });
        // Hidden chrome can still reserve its last allocation. Use one
        // non-interactive spacer that follows the visible dock or reveal tab.
        this._strut = new St.Widget({reactive: false});
        this._strut.connect('destroy', () => { this._strut = null; });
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
        if (!win || win.is_override_redirect() || this._trackedWindows.has(win) ||
            ![Meta.WindowType.NORMAL, Meta.WindowType.DIALOG, Meta.WindowType.MODAL_DIALOG,
                Meta.WindowType.UTILITY].includes(win.get_window_type()))
            return;
        const ids = ['position-changed', 'size-changed', 'workspace-changed', 'notify::minimized', 'notify::fullscreen']
            .map(signal => win.connect(signal, () => this._queueWindows()));
        ids.push(win.connect('unmanaged', () => {
            this._untrackWindow(win);
            this._queueWindows();
        }));
        this._trackedWindows.set(win, ids);
        this._queueIcons();
        this._queueWindows();
    }

    _untrackWindow(win) {
        this._restoreIcon(win);
        this._clearClip(win);
        for (const id of this._trackedWindows.get(win))
            win.disconnect(id);
        this._trackedWindows.delete(win);
    }

    _restoreIcon(win) {
        const saved = this._icons.get(win);
        if (!saved)
            return;
        const [valid, current] = win.get_icon_geometry();
        if (valid && current.equal(saved.rect))
            win.set_icon_geometry(saved.previous);
        this._icons.delete(win);
    }

    _queueIcons() {
        if (this._iconPaint)
            return;
        // Read stage coordinates after layout, including any page or scale change.
        this._iconPaint = global.stage.connect('before-paint', () => {
            global.stage.disconnect(this._iconPaint);
            this._iconPaint = 0;
            this._syncIcons();
        });
    }

    _syncIcons() {
        const grip = this._tab?.mapped ? this._tab : null;
        for (const win of this._trackedWindows.keys()) {
            const target = grip ?? this._dock?.targets.get(win) ?? this._overview;
            if (!this._available || win.skip_taskbar || !target?.mapped) {
                this._restoreIcon(win);
                continue;
            }
            const [x, y] = target.get_transformed_position();
            const [w, h] = target.get_transformed_size();
            // Aim at the grip itself, not its full-width touch area. Ignore
            // the temporary slide offset when the taskbar is being revealed.
            const limit = 108 * this._scale.scale_factor;
            const width = grip && !this._side.vertical ? Math.min(w, limit) : w;
            const height = grip && this._side.vertical ? Math.min(h, limit) : h;
            const rect = new Mtk.Rectangle({
                x: Math.round(x + (w - width) / 2 - (grip ? 0 : this._frame.translation_x)),
                y: Math.round(y + (h - height) / 2 - (grip ? 0 : this._frame.translation_y)),
                width: Math.max(1, Math.round(width)),
                height: Math.max(1, Math.round(height)),
            });
            const [valid, current] = win.get_icon_geometry();
            if (valid && current.equal(rect))
                continue;
            const saved = this._icons.get(win);
            const previous = valid && saved && current.equal(saved.rect)
                ? saved.previous : (valid ? current : null);
            this._icons.set(win, {rect, previous});
            win.set_icon_geometry(rect);
        }
    }

    _queueWindows() {
        if (this._windowLater)
            return;
        this._windowLater = global.compositor.get_laters().add(Meta.LaterType.BEFORE_REDRAW, () => {
            this._windowLater = 0;
            this._syncWindows();
            return GLib.SOURCE_REMOVE;
        });
    }

    _clearClip(win) {
        const actor = this._clips.get(win);
        if (!actor)
            return;
        this._clips.delete(win);
        if (actor === win.get_compositor_private())
            actor.remove_clip();
    }

    _clipOverflow(win, bottom) {
        // While Mutter owns a drag or a client is still resizing, mask the
        // overflow before paint. Never replace a clip set by another owner.
        const actor = win.get_compositor_private();
        if (!actor || (actor.has_clip && !this._clips.has(win)))
            return;
        const buffer = win.get_buffer_rect();
        const local = this._side.local(buffer);
        const clip = this._side.screen({...local, height: Math.max(0, bottom - local.y)});
        actor.set_clip(clip.x - buffer.x, clip.y - buffer.y, clip.width, clip.height);
        this._clips.set(win, actor);
    }

    _syncWindows() {
        const monitor = Main.layoutManager.primaryMonitor;
        if (!this._available || !monitor || Main.overview.visible || !this._strut) {
            for (const win of this._clips.keys())
                this._clearClip(win);
            return;
        }
        const workspace = global.workspace_manager.get_active_workspace();
        const top = this._side.local(Main.layoutManager.getWorkAreaForMonitor(monitor.index)).y;
        const bottom = this._edge.y + this._edge.height - this._reserved;
        let occupied = false;
        for (const win of this._trackedWindows.keys()) {
            const rect = this._side.local(win.get_frame_rect());
            if (win.minimized || win.is_fullscreen() || win.get_monitor() !== monitor.index ||
                !win.located_on_workspace(workspace) || !win.showing_on_its_workspace() ||
                !meetsDock(rect, this._edge)) {
                this._clearClip(win);
                continue;
            }
            occupied = true;
            if (rect.y + rect.height <= bottom) {
                this._clearClip(win);
                continue;
            }
            // Move normal frames away from the dock during a drag. Leave interactive resize
            // negotiation to Mutter and constrain oversized clients on release.
            if ((win !== this._dragged || this._moving) && !maximized(win) &&
                !(this._side.vertical ? win.maximized_horizontally : win.maximized_vertically) && win.allows_move()) {
                const fit = fitAboveDock(rect, top, bottom, win !== this._dragged && win.allows_resize());
                if (fit) {
                    const next = this._side.screen({...rect, ...fit});
                    if (fit.height !== rect.height)
                        win.move_resize_frame(false, next.x, next.y, next.width, next.height);
                    else
                        win.move_frame(false, next.x, next.y);
                }
            }
            const current = this._side.local(win.get_frame_rect());
            if (current.y + current.height > bottom)
                this._clipOverflow(win, bottom);
            else
                this._clearClip(win);
        }
        if (this._mode !== 2 || !this._tab || this._pressed || this._keyboardOpen())
            return;
        if (!occupied) {
            this._stopHide();
            if (this._tab.visible)
                this._setCollapsed(false);
        } else if (!this._tab.visible && !this._hideId) {
            this._startHide();
        }
    }

    _keyboardOpen() {
        return Main.keyboard.visible && Main.layoutManager.keyboardIndex === Main.layoutManager.primaryIndex;
    }

    _restoreKeyboard() {
        if (!this._keyboardOffset)
            return;
        const box = Main.layoutManager.keyboardBox;
        const {translation, left, scale, clip} = this._keyboardOffset;
        box.translation_x = left;
        box.scale_x = scale;
        box.translation_y = translation;
        if (clip)
            box.set_clip(...clip);
        else
            box.remove_clip();
        this._keyboardOffset = null;
    }

    _syncText() {
        const reserved = this._available ? this._edge?.height ?? 0 : 0;
        this._text?.sync(reserved, this._scale.scale_factor, this._side);
    }

    _onKeyboard() {
        this._text?.keyboardChanged();
        this._syncText();
        if (!this._frame || !this._strut || !this._available || !this._reserved || this._placingKeyboard)
            return;
        this._scheduleHide();
        this._positionKeyboard();
        this._queueWindows();
    }

    _positionKeyboard() {
        const layout = Main.layoutManager;
        const monitor = layout.primaryMonitor;
        const box = layout.keyboardBox;
        if (!this._available || !this._reserved || !monitor || this._side.name === 'top' ||
            layout.keyboardIndex !== monitor.index) {
            this._restoreKeyboard();
            return;
        }
        // The keyboard actor slides up inside a box anchored on the screen
        // bottom. Shift that box by the dock height so the keys land above it.
        this._placingKeyboard = true;
        try {
            this._keyboardOffset ??= {
                translation: box.translation_y, left: box.translation_x, scale: box.scale_x,
                clip: box.has_clip ? box.get_clip() : null,
            };
            const inset = this._side.vertical ? this._reserved : 0;
            box.scale_x = this._keyboardOffset.scale * (monitor.width - inset) / monitor.width;
            box.translation_x = this._keyboardOffset.left + (this._side.name === 'left' ? inset : 0);
            if (this._side.vertical) {
                box.translation_y = this._keyboardOffset.translation;
                if (this._keyboardOffset.clip)
                    box.set_clip(...this._keyboardOffset.clip);
                else
                    box.remove_clip();
                return;
            }
            const shift = this._keyboardOffset.translation - this._reserved;
            if (box.translation_y !== shift)
                box.translation_y = shift;
            box.set_clip(0, -monitor.height, monitor.width, monitor.height);
        } finally {
            this._placingKeyboard = false;
        }
    }

    _reserve(height) {
        this._reserved = height;
        this._applyChrome();
    }

    _applyChrome() {
        const monitor = Main.layoutManager.primaryMonitor;
        if (!this._strut || !monitor || !this._edge)
            return;
        const strip = this._side.strip(monitor, Math.max(1, Math.round(this._reserved)));
        this._strut.set_position(strip.x, strip.y);
        this._strut.set_size(strip.width, strip.height);
        this._positionKeyboard();
        this._queueWindows();
        Main.layoutManager._queueUpdateRegions?.();
    }

    _syncTab(compact, width, scale) {
        this._mode = compact || this._reading ? 1 : this._settings.get_int('hide-mode');
        if (!this._mode) {
            this._tab?.destroy();
            this._tab = null;
            return;
        }
        if (!this._tab) {
            const tab = new St.Button({accessible_name: 'Show taskbar', style_class: 'lt-tab',
                can_focus: true, visible: false});
            if (this._side.vertical) {
                tab.style_class = 'lt-side-tab';
                tab.set_child(new St.Widget({style_class: 'lt-side-grip', x_align: center, y_align: center}));
                tab.x_align = tab.y_align = center;
            }
            this._tab = tab;
            tab.connect('clicked', () => this._scheduleHide());
            tab.connect('touch-event', (_, event) => {
                if (event.type() === Clutter.EventType.TOUCH_END)
                    this._scheduleHide();
                return Clutter.EVENT_STOP;
            });
            Main.layoutManager.addChrome(tab);
        }
        const monitor = this._side.local(Main.layoutManager.primaryMonitor);
        const target = compact ? Math.min(width, 180 * scale) : width;
        const start = this._side.vertical ? this._frame.y : this._frame.x;
        const tab = this._side.screen({x: start + Math.round((width - target) / 2),
            y: monitor.y + monitor.height - 24 * scale, width: target, height: 24 * scale});
        this._tab.set_size(tab.width, tab.height);
        this._tab.set_position(tab.x, tab.y);
    }

    _setCollapsed(collapsed) {
        const {height} = this._edge;
        const axis = this._side.translation;
        const offset = height * this._side.sign;
        const tabSize = this._side.vertical ? this._tab?.width : this._tab?.height;
        const slide = collapsed && this._frame.visible && this._motion.enable_animations &&
            this._settings.get_boolean('auto-animate') && !this._sliding;
        // Keep the whole area reserved until the last visible animation frame.
        if (!slide)
            this._reserve(collapsed ? tabSize : height);
        const reveal = !this._frame.visible;
        if (slide) {
            this._sliding = true;
            const frame = this._frame;
            frame.ease({[axis]: offset, duration: 135, mode: Clutter.AnimationMode.EASE_IN_CUBIC,
                onStopped: finished => {
                    this._sliding = false;
                    if (finished && frame === this._frame && this._tab?.visible) {
                        frame.hide();
                        frame[axis] = 0;
                        this._reserve(tabSize);
                    }
                }});
        } else {
            if (!collapsed && this._sliding) {
                this._frame.remove_all_transitions();
                this._frame[axis] = 0;
            }
            this._frame.visible = this._available && !collapsed;
        }
        if (reveal && this._frame.visible && this._motion.enable_animations &&
            this._settings.get_boolean('auto-animate')) {
            this._frame[axis] = offset;
            this._frame.ease({[axis]: 0, duration: 180, mode: Clutter.AnimationMode.EASE_OUT_CUBIC});
        }
        if (this._tab)
            this._tab.visible = this._available && collapsed;
        this._queueIcons();
    }

    _scheduleHide() {
        this._stopHide();
        if (!this._tab || !this._available)
            return;
        this._setCollapsed(false);
        if (!Main.overview.visible && !this._keyboardOpen() && this._mode === 1)
            this._startHide();
    }

    _startHide() {
        this._hideId = GLib.timeout_add(GLib.PRIORITY_DEFAULT,
            this._settings.get_int('hide-delay') * 1000, () => {
                if (this._keyboardOpen() || this._pressed || this._stroke || this._overlay || this._pad || this._dock?.menu?.isOpen || this._panelStrip?.open)
                    return GLib.SOURCE_CONTINUE;
                this._hideId = 0;
                this._setCollapsed(true);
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
        this._queueIcons();
        this._pressed = false;
        const overview = Main.overview.visible;
        const {available, compact, collapsed} = dockVisibility({
            locked: Main.sessionMode.isLocked, overview, hiddenApp: this._hideApp,
            game: this._game, keyboard: this._keyboardOpen(),
            fullscreen: !!monitor?.inFullscreen && this._settings.get_boolean('hide-fullscreen'),
        });
        this._available = !!monitor && available;
        this._syncDash(overview && this._available);
        this._frame.remove_all_transitions();
        this._frame[this._side.translation] = 0;
        this._frame.visible = this._available;
        if (!monitor || !this._available) {
            this._syncText();
            this._strut.set_size(0, 0);
            this._reserved = 0;
            this._restoreKeyboard();
            this._queueWindows();
            return;
        }
        const size = this._size;
        const scale = this._scale.scale_factor;
        const local = this._side.local(monitor);
        const width = Math.min(local.width,
            Math.max(8 * size, Math.round(local.width * [1, 0.86, 0.66][this._layout])));
        const height = size + 2 * this._settings.get_int('padding') * scale;
        const gap = width === local.width ? 0 : 12 * scale;
        const narrow = width < 8 * size;
        for (const key of this._keys)
            key.visible = !narrow;
        this._spaces.destroy_all_children();
        const manager = global.workspace_manager;
        let room = width - size - (narrow ? 0 : this._keys.length * size);
        const minimum = 3 * (size + this._settings.get_int('gap') * scale);
        room = minimum + this._panelStrip.fit(room - minimum);
        const spaceWidth = size;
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
        const [x, y] = placement(local, width, height, this._settings.get_int('placement'), gap);
        const frame = this._side.screen({x, y, width, height});
        this._frame.set_size(frame.width, frame.height);
        this._frame.set_position(frame.x, frame.y);
        this._updateBlur();
        const reserved = height + gap;
        this._edge = {...local, y: local.y + local.height - reserved, height: reserved};
        this._syncText();
        this._syncTab(compact, width, scale);
        if (collapsed)
            this._frame.hide();
        this._setCollapsed(collapsed);
        if (!collapsed && !overview && !this._keyboardOpen() && this._mode === 1)
            this._startHide();
        this._dock?.resize(room);
    }

    _cancel() {
        const tracker = this._stroke?.tracker;
        if (tracker) {
            this._stroke.tracker = null;
            Main.overview._gestureEnd(tracker, 150, 0);
        }
        this._hint?.hide();
        this._stroke = null;
        if (this._dock?.drag)
            this._dock.cancelDrag();
    }

    _preview(dx, dy, elapsed) {
        const s = this._stroke;
        const key = gesture(dx, dy, elapsed, s.threshold, s.excursion);
        const state = key && key !== 'tap' && this._settings.get_string(key) !== 'none'
            ? key : 'press';
        if (s.state !== state) {
            s.state = state;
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
                    const m = this._side.inset(Main.layoutManager.primaryMonitor, this._edge.height + 8);
                    this._hint.set_position(Math.clamp(s.x - w / 2, m.x, m.x + m.width - w),
                        Math.clamp(s.y - h / 2, m.y, m.y + m.height - h));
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
            if (this._settings.get_boolean('stylus-guard') &&
                GLib.get_monotonic_time() - (this._pen ?? 0) < 500000)
                return Clutter.EVENT_STOP;
            const target = global.stage.get_event_actor(event);
            const entry = this._panelStrip.hit(target);
            let key = target;
            while (key && key !== this._frame && !(key instanceof St.Button))
                key = key.get_parent();
            if (key === this._frame)
                key = null;
            const item = this._dock.items.find(i => i.button === key);
            const second = !!this._tapId && !entry && !key;
            if (this._tapId) {
                GLib.Source.remove(this._tapId);
                this._tapId = 0;
            }
            this._stroke = {x, y, slot, start: event.get_time(), excursion: 0, key, entry, item, second,
                threshold: this._settings.get_int('threshold'), animate: this._motion.enable_animations};
            if (item)
                this._dock.touch(key, item.app, event);
            return Clutter.EVENT_STOP;
        }
        const s = this._stroke;
        if (!s || s.slot !== slot)
            return Clutter.EVENT_STOP;
        const scale = this._scale.scale_factor;
        const [dx, dy] = this._side.delta((x - s.x) / scale, (y - s.y) / scale);
        s.excursion = Math.max(s.excursion, Math.abs(dx), Math.abs(dy));
        const elapsed = (event.get_time() - s.start) >>> 0;
        if (s.item) {
            // A quick movement always navigates. Pause before dragging a pin.
            if (!this._dock.drag) {
                this._cancel();
                return Clutter.EVENT_STOP;
            }
            if (s.excursion > 12 && !s.dragging) {
                s.dragging = elapsed >= 220 && this._settings.get_boolean('drag-icons') && !this._blocked;
                if (!s.dragging) {
                    this._dock.cancelDrag();
                    s.item = null;
                }
            }
            if (s.item) {
                if (s.dragging || type === Clutter.EventType.TOUCH_END)
                    this._dock.touch(s.key, s.item.app, event);
                if (type === Clutter.EventType.TOUCH_END)
                    this._cancel();
                return Clutter.EVENT_STOP;
            }
        }
        if (this._blocked && s.excursion > 12) {
            this._cancel();
            return Clutter.EVENT_STOP;
        }
        const overview = Main.overview;
        if (type === Clutter.EventType.TOUCH_UPDATE && s.animate) {
            if (!s.tracker && !overview.visible &&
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
            this._preview(dx, dy, elapsed);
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
                if (s.entry) {
                    this._panelStrip.activate(s.entry);
                } else if (s.key) {
                    if (this._bar.contains(s.key) && s.key.reactive)
                        s.key.emit('clicked', 1);
                } else if (s.second) {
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
            } else if (key === 'hold' && s.key === this._overview && !this._blocked) {
                this._open();
            } else if (this._blocked) {
                return Clutter.EVENT_STOP;
            } else if (dy > s.threshold/2 && dy > Math.abs(dx) && this._tab && !overview.visible && !this._keyboardOpen()) {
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
            if (this._keyboardOpen())
                Main.keyboard.close();
            else if (Main.keyboard.keyboardActor)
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
        if (this._panelLater) {
            global.compositor.get_laters().remove(this._panelLater);
            this._panelLater = 0;
        }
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
        // A tool can be dismissed in the same event that opened it.
        // Only put it on stage if it survives until the next frame.
        this._panelLater = global.compositor.get_laters().add(Meta.LaterType.BEFORE_REDRAW, () => {
            this._panelLater = 0;
            Main.layoutManager.addTopChrome(panel);
            const [, , w, h] = panel.get_preferred_size();
            const factor = Math.min(1, rect.width/w, rect.height/h);
            panel.set_scale(factor, factor);
            panel.set_position(...placement(rect, w*factor, h*factor, this._settings.get_int('placement'), 12*scale));
            return GLib.SOURCE_REMOVE;
        });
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
        if (this._iconPaint)
            global.stage.disconnect(this._iconPaint);
        this._iconPaint = 0;
        for (const win of this._trackedWindows.keys())
            this._untrackWindow(win);
        this._dragged = null;
        if (this._windowLater)
            global.compositor.get_laters().remove(this._windowLater);
        this._windowLater = 0;
        this._close();
        this._cancel();
        this._destroyBar();
        this._restoreKeyboard();
        this._syncDash(false);
        this._restoreSpeed();
        this._hint?.destroy();
        this._hint = null;
        this._text?.destroy();
        this._text = null;
        this._quick?.restore();
        this._quick = null;
        this._tablet.destroy();
        this._tablet = null;
        this._keysDevice = this._hidden = null;
        this._settings = this._scale = this._motion = null;
    }
}
