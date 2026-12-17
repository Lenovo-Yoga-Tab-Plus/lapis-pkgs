// SPDX-License-Identifier: GPL-2.0-only
import Clutter from 'gi://Clutter';
import {dockPage} from './gestures.js';
import GLib from 'gi://GLib';
import Shell from 'gi://Shell';
import St from 'gi://St';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as AppFavorites from 'resource:///org/gnome/shell/ui/appFavorites.js';
import {AppMenu} from 'resource:///org/gnome/shell/ui/appMenu.js';
import {PopupMenuManager} from 'resource:///org/gnome/shell/ui/popupMenu.js';

const center = Clutter.ActorAlign.CENTER;

export class Dock {
    constructor(bar, settings, size) {
        this.settings = settings;
        this.size = size;
        this.apps = Shell.AppSystem.get_default();
        this.pins = AppFavorites.getAppFavorites();
        this.manager = new PopupMenuManager(bar);
        this.row = new St.BoxLayout({x_expand: true, x_align: center, y_align: center});
        bar.add_child(this.row);
        this.page = 0;
        this.items = [];
        this.signals = [];
        this.watched = new Map();
        for (const [source, signal] of [
            [this.apps, 'app-state-changed'], [this.apps, 'installed-changed'],
            [this.pins, 'changed'], [global.display, 'notify::focus-window'],
            [global.display, 'window-demands-attention'], [global.display, 'window-marked-urgent'],
            [global.workspace_manager, 'active-workspace-changed'],
            [global.display, 'window-entered-monitor'],
        ])
            this.signals.push([source, source.connect(signal, () => this.queue())]);
    }

    queue() {
        if (this.idle)
            return;
        this.idle = GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
            this.idle = 0;
            this.refresh();
            return GLib.SOURCE_REMOVE;
        });
    }

    windows(app) {
        const workspace = global.workspace_manager.get_active_workspace();
        const local = this.settings.get_boolean('local-windows');
        return app.get_windows().filter(w => !w.skip_taskbar && (!local || w.located_on_workspace(workspace)));
    }

    resize(width) {
        this.slots = Math.max(3, Math.floor(width / this.size));
        this.refresh();
    }

    refresh() {
        const running = this.apps.get_running();
        for (const [app, id] of this.watched) {
            if (!running.includes(app)) {
                app.disconnect(id);
                this.watched.delete(app);
            }
        }
        for (const app of running) {
            if (!this.watched.has(app))
                this.watched.set(app, app.connect('windows-changed', () => this.queue()));
        }
        const pins = this.settings.get_boolean('pinned') ? this.pins.getFavorites() : [];
        const tasks = this.settings.get_boolean('running')
            ? running.filter(a => this.windows(a).length) : [];
        const {order, last, page, paged, visible} = dockPage(pins, tasks,
            this.order ?? [], this.slots, this.page);
        this.order = order;
        this.page = page;
        if (this.last !== last || this.current !== this.page || visible.length !== this.items.length ||
            visible.some((app, i) => this.items[i].app !== app)) {
            this.close();
            this.row.destroy_all_children();
            this.last = last;
            this.current = this.page;
            if (paged)
                this.arrow(-1, this.page > 0);
            this.items = visible.map(app => this.makeItem(app));
            if (paged)
                this.arrow(1, this.page < last);
        }
        for (const {app, button, frost} of this.items) {
            const wins = this.windows(app);
            const active = wins.includes(global.display.focus_window);
            button.checked = active;
            const urgent = wins.some(w => w.demands_attention || w.urgent);
            frost.visible = wins.length > 0;
            frost.style_class = urgent ? 'lt-frost lt-attention' : 'lt-frost';
            button.accessible_name = app.get_name() + (wins.length ? ' · ' + wins.length + ' open' : '');
        }
    }

    arrow(delta, enabled) {
        const button = new St.Button({style_class: 'lt-key', reactive: enabled,
            can_focus: enabled, opacity: enabled ? 255 : 75, width: this.size, height: this.size,
            accessible_name: delta < 0 ? 'Previous apps' : 'More apps',
            child: new St.Icon({icon_name: delta < 0 ? 'go-previous-symbolic' : 'go-next-symbolic'})});
        button.connect('clicked', () => {
            this.page += delta;
            this.queue();
        });
        this.row.add_child(button);
    }

    makeItem(app) {
        const stack = new St.Widget({layout_manager: new Clutter.BinLayout()});
        // Tint the shared blurred backdrop once per running icon. Keep the
        // icon itself sharp and avoid resampling the screen for each window.
        const inset = 3 * St.ThemeContext.get_for_stage(global.stage).scale_factor;
        const frost = new St.Widget({style_class: 'lt-frost', visible: false,
            x_align: center, y_align: center,
            width: this.size - 2 * inset, height: this.size - 2 * inset});
        stack.add_child(frost);
        const face = app.create_icon_texture([32, 38, 44][this.settings.get_int('size')]);
        face.x_align = face.y_align = center;
        stack.add_child(face);
        const button = new St.Button({child: stack, can_focus: true, style_class: 'lt-app',
            width: this.size, height: this.size, button_mask: (St.ButtonMask.PRIMARY ?? St.ButtonMask.ONE) |
                (St.ButtonMask.MIDDLE ?? St.ButtonMask.TWO) | (St.ButtonMask.SECONDARY ?? St.ButtonMask.THREE)});
        button.connect('clicked', (_actor, which) => {
            if (which === 3)
                this.popup(button, app);
            else if (which === 2 && app.can_open_new_window()) {
                app.open_new_window(-1);
                Main.overview.hide();
            } else
                this.activate(app);
        });
        button.connect('popup-menu', () => {
            this.popup(button, app);
            return true;
        });
        if (Clutter.LongPressGesture) {
            const hold = new Clutter.LongPressGesture();
            hold.connect('recognize', () => this.popup(button, app));
            button.add_action(hold);
        } else {
            let start;
            button.connect('touch-event', (_, event) => {
                if (event.type() === Clutter.EventType.TOUCH_BEGIN)
                    start = event.get_time();
                if (event.type() === Clutter.EventType.TOUCH_END && event.get_time() - start >= 450) {
                    button.fake_release();
                    this.popup(button, app);
                    return Clutter.EVENT_STOP;
                }
                return Clutter.EVENT_PROPAGATE;
            });
        }
        this.row.add_child(button);
        return {app, button, frost};
    }

    activate(app) {
        const windows = this.windows(app).sort((a, b) => a.get_stable_sequence() - b.get_stable_sequence());
        const index = windows.indexOf(global.display.focus_window);
        if (!windows.length) {
            if (this.settings.get_boolean('local-windows') && app.get_windows().length && app.can_open_new_window())
                app.open_new_window(-1);
            else
                app.activate();
            Main.overview.hide();
        } else if (Main.overview.visible || index < 0) {
            Main.activateWindow(this.windows(app)[0]);
        } else if (windows.length > 1) {
            Main.activateWindow(windows[(index + 1) % windows.length]);
        } else if (this.settings.get_boolean('tap-minimize') && windows[0].can_minimize()) {
            windows[0].minimize();
        }
    }

    popup(button, app) {
        this.close();
        const menu = new AppMenu(button, St.Side.BOTTOM, {favoritesSection: true, showSingleWindows: true});
        this.menu = menu;
        menu.setApp(app);
        const pins = this.pins.getFavorites();
        const index = pins.indexOf(app);
        if (index >= 0 && global.settings.is_writable('favorite-apps')) {
            for (const delta of [-1, 1]) {
                if (pins[index + delta])
                    menu.addAction(delta < 0 ? 'Move earlier' : 'Move later', () =>
                        this.pins.moveFavoriteToPos(app.get_id(), index + delta));
            }
        }
        Main.uiGroup.add_child(menu.actor);
        this.manager.addMenu(menu);
        menu.open();
    }

    close() {
        this.menu?.destroy();
        this.menu = null;
    }

    destroy() {
        this.close();
        for (const [source, id] of [...this.signals, ...this.watched])
            source.disconnect(id);
        if (this.idle)
            GLib.Source.remove(this.idle);
    }
}
