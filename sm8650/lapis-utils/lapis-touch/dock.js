// SPDX-License-Identifier: GPL-2.0-only
import Clutter from 'gi://Clutter';
import {dockPage} from './gestures.js';
import GLib from 'gi://GLib';
import Shell from 'gi://Shell';
import St from 'gi://St';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as AppFavorites from 'resource:///org/gnome/shell/ui/appFavorites.js';
import {AppMenu} from 'resource:///org/gnome/shell/ui/appMenu.js';
import {PopupMenuManager, PopupMenu, PopupSubMenuMenuItem, PopupBaseMenuItem} from 'resource:///org/gnome/shell/ui/popupMenu.js';

const center = Clutter.ActorAlign.CENTER;

export class Dock {
    constructor(bar, settings, size, tile, protectedApp, onHold, onTargetsChanged, edge) {
        this.edge = edge;
        this.side = St.Side[edge.name.toUpperCase()];
        this.onTargetsChanged = onTargetsChanged;
        this.targets = new Map();
        this.onHold = onHold;
        this.protectedApp = protectedApp;
        this.tile = tile;
        this.scale = St.ThemeContext.get_for_stage(global.stage).scale_factor;
        this.gap = settings.get_int('gap');
        this.groups = [1, 2, 3].map(number => ({
            number, members: [], get_name: () => 'Folder ' + number,
            create_icon_texture: size => new St.Icon({icon_name: 'folder-symbolic', icon_size: size}),
        }));
        this.settings = settings;
        this.size = size;
        this.apps = Shell.AppSystem.get_default();
        this.pins = AppFavorites.getAppFavorites();
        this.manager = new PopupMenuManager(bar);
        this.row = new St.BoxLayout({
            orientation: edge.vertical ? Clutter.Orientation.VERTICAL : Clutter.Orientation.HORIZONTAL,
            x_expand: !edge.vertical, y_expand: edge.vertical, x_align: center, y_align: center});
        this.row.style = 'spacing: ' + this.gap + 'px;';
        bar.add_child(this.row);
        this.row.connect('destroy', () => this.destroy());
        this.row.connect('notify::allocation', () => this.onTargetsChanged());
        this.page = 0;
        this.items = [];
        this.signals = [];
        this.watched = new Map();
        if (settings.get_boolean('badges'))
            this.watchNotifications();
        for (const [source, signal] of [
            [this.apps, 'app-state-changed'], [this.apps, 'installed-changed'],
            [this.pins, 'changed'], [global.display, 'notify::focus-window'],
            [global.display, 'window-demands-attention'], [global.display, 'window-marked-urgent'],
            [global.workspace_manager, 'active-workspace-changed'],
            [global.display, 'window-entered-monitor'],
        ])
            this.signals.push([source, source.connect(signal, () => this.queue())]);
    }

    watchNotifications() {
        const sources = new Map();
        const attach = source => {
            if (!sources.has(source)) {
                const id = source.connect('notify::count', () => this.queue());
                sources.set(source, id);
            }
            this.queue();
        };
        const detach = source => {
            if (sources.has(source))
                source.disconnect(sources.get(source));
            sources.delete(source);
            this.queue();
        };
        const tray = Main.messageTray;
        // Shell can dispose the tray before the dock during logout. Let
        // the signal tracker disconnect when either actor is destroyed.
        tray.connectObject(
            'source-added', (_, s) => attach(s),
            'source-removed', (_, s) => detach(s),
            this.row);
        for (const source of tray.getSources())
            attach(source);
        this.sources = sources;
    }

    grouped(pins) {
        const assignments = this.settings.get_strv('folders');
        const result = [];
        for (const group of this.groups)
            group.members = [];
        for (const app of pins) {
            const group = this.groups.find(g => assignments.includes(g.number + ':' + app.get_id()));
            if (group) {
                if (!group.members.length)
                    result.push(group);
                group.members.push(app);
            } else {
                result.push(app);
            }
        }
        return result;
    }

    groupApp(app, number) {
        const entries = this.settings.get_strv('folders').filter(e => e.slice(2) !== app.get_id());
        if (number)
            entries.push(number + ':' + app.get_id());
        this.settings.set_strv('folders', entries);
    }

    folderMenu(button, group) {
        this.close();
        const menu = new PopupMenu(button, 0.5, this.side);
        this.menu = menu;
        for (const app of group.members) {
            const entry = menu.addAction(app.get_name(), () => this.activate(app));
            entry.insert_child_at_index(app.create_icon_texture(26), 0);
        }
        const edit = new PopupSubMenuMenuItem('Remove from folder');
        menu.addMenuItem(edit);
        for (const app of group.members)
            edit.menu.addAction(app.get_name(), () => this.groupApp(app, 0));
        Main.uiGroup.add_child(menu.actor);
        this.manager.addMenu(menu);
        menu.open();
    }

    cancelDrag() {
        if (this.hold)
            GLib.Source.remove(this.hold);
        this.hold = 0;
        this.ghost?.destroy();
        this.ghost = null;
        if (this.drag)
            this.drag.button.opacity = 255;
        this.drag = null;
        for (const {face} of this.items)
            face.set_scale(1, 1);
    }

    touch(button, app, event) {
        const type = event.type();
        if (type === Clutter.EventType.TOUCH_CANCEL) {
            this.cancelDrag();
            return Clutter.EVENT_STOP;
        }
        const [x, y] = event.get_coords();
        if (type === Clutter.EventType.TOUCH_BEGIN) {
            if (this.drag) {
                this.cancelDrag();
                return Clutter.EVENT_STOP;
            }
            this.drag = {button, app, x, y};
            if (this.protectedApp)
                return Clutter.EVENT_STOP;
            this.hold = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 480, () => {
                this.hold = 0;
                this.onHold();
                this.cancelDrag();
                this.popup(button, app);
                return GLib.SOURCE_REMOVE;
            });
            if (this.settings.get_boolean('magnify') && St.Settings.get().enable_animations)
                this.items.find(i => i.button === button)?.face.set_scale(1.12, 1.12);
            return Clutter.EVENT_STOP;
        }
        const d = this.drag;
        if (!d || d.button !== button)
            return Clutter.EVENT_STOP;
        const [dx, dy] = this.edge.delta(x - d.x, y - d.y);
        if (this.protectedApp) {
            if (Math.max(Math.abs(dx), Math.abs(dy)) > 12 * this.scale)
                this.cancelDrag();
            else if (type === Clutter.EventType.TOUCH_END) {
                this.cancelDrag();
                this.launch(button, app);
            }
            return Clutter.EVENT_STOP;
        }
        if (Math.max(Math.abs(dx), Math.abs(dy)) > 12 * this.scale && !d.moved) {
            d.moved = true;
            if (this.hold)
                GLib.Source.remove(this.hold);
            this.hold = 0;
            if (this.settings.get_boolean('drag-icons')) {
                this.ghost = app.create_icon_texture(40);
                this.ghost.reactive = false;
                Main.uiGroup.add_child(this.ghost);
                button.opacity = 120;
            }
        }
        let target;
        if (d.moved) {
            this.ghost?.set_position(x - 20*this.scale, y - 40*this.scale);
            for (const item of this.items) {
                const [left, top] = item.button.get_transformed_position();
                const distance = Math.abs((this.edge.vertical ? top - y : left - x) + this.size / 2);
                if (distance < this.size/2)
                    target = item;
                if (this.settings.get_boolean('magnify') && St.Settings.get().enable_animations) {
                    const zoom = 1 + 0.22 * Math.max(0, 1 - distance/this.size);
                    item.face.set_scale(zoom, zoom);
                }
            }
        }
        if (type !== Clutter.EventType.TOUCH_END)
            return Clutter.EVENT_STOP;
        this.cancelDrag();
        if (!d.moved) {
            this.launch(button, app);
            return Clutter.EVENT_STOP;
        }
        if (app.members)
            return Clutter.EVENT_STOP;
        const m = Main.layoutManager.primaryMonitor;
        const win = this.windows(app)[0];
        if (dy < -this.size && Math.abs(dy) > Math.abs(dx) && win &&
            x > m.x + this.size && x < m.x + m.width - this.size) {
            if (win.can_minimize())
                win.minimize();
        } else if (this.settings.get_boolean('drag-icons')) {
            if (win && Math.abs(dy) >= this.size &&
                (x < m.x+this.size || x > m.x+m.width-this.size)) {
                this.tile(win, x < m.x + m.width/2);
            } else if (target && target.app !== app && Math.abs(dy) < this.size &&
                global.settings.is_writable('favorite-apps')) {
                const index = this.pins.getFavorites().indexOf(target.app);
                if (target.app.members && this.pins.isFavorite(app.get_id()))
                    this.groupApp(app, target.app.number);
                else if (index >= 0 && this.pins.isFavorite(app.get_id()))
                    this.pins.moveFavoriteToPos(app.get_id(), index);
                else if (index >= 0 && app.get_app_info())
                    this.pins.addFavoriteAtPos(app.get_id(), index);
            }
        } else if (target && Math.abs(dy) < this.size/2)
            this.launch(target.button, target.app);
        return Clutter.EVENT_STOP;
    }

    launch(button, app) {
        if (app.members) {
            this.folderMenu(button, app);
            return;
        }
        if (this.settings.get_boolean('auto-animate') && St.Settings.get().enable_animations) {
            const face = this.items.find(i => i.app === app)?.face;
            if (face) {
                face.set_scale(0.82, 0.82);
                face.ease({scale_x: 1, scale_y: 1, duration: 280, mode: Clutter.AnimationMode.EASE_OUT_BACK});
            }
        }
        this.activate(app);
    }

    queue() {
        if (this.dead)
            return;
        if (this.idle)
            return;
        this.idle = GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
            this.idle = 0;
            this.refresh();
            return GLib.SOURCE_REMOVE;
        });
    }

    windows(app) {
        if (app.members)
            return app.members.flatMap(a => this.windows(a));
        const workspace = global.workspace_manager.get_active_workspace();
        const local = this.settings.get_boolean('local-windows');
        return app.get_windows().filter(w => !w.skip_taskbar && (!local || w.located_on_workspace(workspace)));
    }

    resize(width) {
        this.slots = Math.max(3, Math.floor(width / (this.size + this.gap * this.scale)));
        this.refresh();
    }

    refresh() {
        if (this.dead)
            return;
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
            ? running.filter(a => !pins.includes(a) && this.windows(a).length) : [];
        const grouped = this.grouped(pins);
        const {order, last, page, paged, visible} = dockPage(grouped, tasks,
            this.order ?? [], this.slots, this.page);
        this.order = order;
        this.page = page;
        if (this.last !== last || this.current !== this.page || visible.length !== this.items.length ||
            visible.some((app, i) => this.items[i].app !== app)) {
            this.close();
            this.cancelDrag();
            this.row.destroy_all_children();
            this.last = last;
            this.current = this.page;
            if (paged)
                this.arrow(-1, this.page > 0);
            this.items = visible.map(app => this.makeItem(app));
            if (paged)
                this.arrow(1, this.page < last);
        }
        this.targets.clear();
        if (paged) {
            const all = [...grouped, ...order];
            const start = all.indexOf(visible[0]);
            for (const [index, app] of all.entries()) {
                if (index >= start && index < start + visible.length)
                    continue;
                const arrow = index < start ? this.row.get_first_child() : this.row.get_last_child();
                for (const win of this.windows(app))
                    this.targets.set(win, arrow);
            }
        }
        for (const {app, button, frost, badge, divider, face} of this.items) {
            divider.visible = this.settings.get_boolean('separator') && pins.length > 0 &&
                app === order[0] && app !== visible[0];
            const apps = app.members ?? [app];
            let count = 0;
            if (this.sources) {
                for (const source of this.sources.keys()) {
                    if (apps.some(a => a === source.app || a.get_name() === source.title))
                        count += source.unseenCount ?? source.count;
                }
            }
            badge.visible = count > 0;
            badge.text = count > 99 ? '99+' : String(count);
            const wins = this.windows(app);
            for (const win of wins)
                this.targets.set(win, face);
            const active = wins.includes(global.display.focus_window);
            button.checked = active;
            const urgent = wins.some(w => w.demands_attention || w.urgent);
            frost.visible = wins.length > 0;
            frost.style_class = urgent ? 'lt-frost lt-attention' : 'lt-frost';
            button.accessible_name = app.get_name() + (wins.length ? ' · ' + wins.length + ' open' : '');
        }
        this.onTargetsChanged();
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
        const labels = this.settings.get_boolean('labels');
        const face = app.create_icon_texture(Math.min(this.settings.get_int('icon-size'),
            Math.max(16, this.size / this.scale - (labels ? 20 : 10))));
        face.set_pivot_point(0.5, 0.5);
        face.x_align = face.y_align = center;
        stack.add_child(face);
        if (labels) {
            face.translation_y = -7 * this.scale;
            const name = new St.Label({text: app.get_name(), style_class: 'lt-caption',
                x_align: center, y_align: Clutter.ActorAlign.END, width: this.size-4*this.scale});
            name.clutter_text.set_line_alignment(1);
            stack.add_child(name);
        }
        const badge = new St.Label({style_class: 'lt-count', visible: false,
            x_align: Clutter.ActorAlign.END, y_align: Clutter.ActorAlign.START});
        stack.add_child(badge);
        const divider = new St.Widget({style_class: 'lt-divider', visible: false, x_align: Clutter.ActorAlign.START, y_align: center});
        stack.add_child(divider);
        const button = new St.Button({child: stack, can_focus: true, style_class: 'lt-app',
            width: this.size, height: this.size, button_mask: (St.ButtonMask.PRIMARY ?? St.ButtonMask.ONE) |
                (St.ButtonMask.MIDDLE ?? St.ButtonMask.TWO) | (St.ButtonMask.SECONDARY ?? St.ButtonMask.THREE)});
        button.connect('clicked', (_actor, which) => {
            if (which === 3 || app.members)
                this.popup(button, app);
            else if (which === 2 && app.can_open_new_window()) {
                app.open_new_window(-1);
                Main.overview.hide();
            } else
                this.launch(button, app);
        });
        button.connect('popup-menu', () => {
            this.popup(button, app);
            return true;
        });
        this.row.add_child(button);
        return {app, button, frost, face, badge, divider};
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
        if (app.members)
            return this.folderMenu(button, app);
        const menu = new AppMenu(button, this.side, {favoritesSection: true, showSingleWindows: true});
        this.menu = menu;
        menu.setApp(app);
        const wins = this.windows(app);
        if (this.settings.get_boolean('previews')) {
            for (const win of wins.slice(0, 3).reverse()) {
                const actor = win.get_compositor_private();
                if (!actor?.width || !actor.height)
                    continue;
                const ratio = Math.min(180*this.scale/actor.width, 90*this.scale/actor.height);
                const preview = new PopupBaseMenuItem();
                const clone = new Clutter.Clone({source: actor, width: actor.width*ratio,
                    height: actor.height*ratio, x_align: center, x_expand: true});
                preview.add_child(clone);
                preview.accessible_name = win.title ?? app.get_name();
                preview.connect('activate', () => {
                    if (win.get_workspace())
                        Main.activateWindow(win);
                });
                menu.addMenuItem(preview, 0);
            }
        }
        if (wins.length) {
            const tools = new PopupSubMenuMenuItem('Window controls');
            menu.addMenuItem(tools);
            const win = wins[0];
            tools.menu.addAction('Tile left', () => this.tile(win, true));
            tools.menu.addAction('Tile right', () => this.tile(win, false));
            for (let i=0; i<global.workspace_manager.n_workspaces; i++) {
                if (win.get_workspace()?.index() !== i)
                    tools.menu.addAction('Move to workspace ' + (i+1), () => win.change_workspace_by_index(i, false));
            }
            if (win.can_close())
                tools.menu.addAction('Close window', () => win.delete(global.get_current_time()));
        }
        if (this.pins.isFavorite(app.get_id())) {
            const folders = new PopupSubMenuMenuItem('Move to dock folder');
            menu.addMenuItem(folders);
            for (const group of this.groups)
                folders.menu.addAction(group.get_name(), () => this.groupApp(app, group.number));
        }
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
        if (this.dead)
            return;
        this.dead = true;
        this.cancelDrag();
        this.close();
        for (const [source, id] of this.sources ?? [])
            source.disconnect(id);
        for (const [source, id] of [...this.signals, ...this.watched])
            source.disconnect(id);
        if (this.idle)
            GLib.Source.remove(this.idle);
    }
}
