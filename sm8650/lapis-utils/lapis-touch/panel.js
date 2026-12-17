// SPDX-License-Identifier: GPL-2.0-only
import St from 'gi://St';
import GLib from 'gi://GLib';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';

// Borrow the existing indicators so their menus, state and updates stay native.
// Never destroy an indicator with the dock, even when preferences rebuild it.
export class PanelStrip {
    constructor(bar, resize) {
        this.resize = resize;
        this.entries = new Map();
        this.signals = [];
        const panel = Main.panel;
        this.sources = [panel._leftBox, panel._centerBox, panel._rightBox];
        this.box = Main.layoutManager.panelBox;
        this.visible = panel.visible;
        this.height = this.box.height_set ? this.box.height : -1;
        for (const key of ['left', 'meters', 'clock', 'extras', 'status']) {
            this[key] = new St.BoxLayout({name: 'panel', style_class: 'lt-panel',
                style: 'background-color: transparent; box-shadow: none; border: none; padding: 0; margin: 0;'});
        }
        // At logout Shell destroys its UI without first disabling extensions.
        // Child destruction must not queue a rebuild against the old panel.
        bar.connect('destroy', () => this.stopUpdates());
        bar.add_child(this.left);
    }

    attach(bar) {
        for (const group of [this.clock, this.extras, this.status])
            bar.add_child(group);
        this.sync();
        for (const source of this.sources)
            this.signals.push([source, source.connect('child-added', () => this.queue())]);
        Main.panel.hide();
        this.box.height = 0;
    }

    queue() {
        if (this.idle || this.dead)
            return;
        this.idle = GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
            this.idle = 0;
            this.sync();
            this.resize();
            return GLib.SOURCE_REMOVE;
        });
    }

    sync() {
        for (const source of this.sources) {
            const children = source.get_children();
            children.forEach((actor, index) => {
                const role = Object.keys(Main.panel.statusArea).find(k =>
                    Main.panel.statusArea[k]?.container === actor);
                const indicator = Main.panel.statusArea[role];
                const group = role === 'dateMenu' ? this.clock :
                    role === 'quickSettings' ? this.status :
                    /system.monitor|systemmonitor|sysmonitor/i.test(role) ? this.meters :
                    source === this.sources[0] ? this.left : this.extras;
                const pointer = indicator?.menu?._boxPointer;
                if (!this.entries.has(actor)) {
                    const destroy = actor.connect('destroy', () => {
                        this.entries.delete(actor);
                        this.queue();
                    });
                    this.entries.set(actor, {source, index, indicator, role, destroy,
                        side: pointer?._userArrowSide ?? St.Side.TOP});
                }
                source.remove_child(actor);
                group.add_child(actor);
                pointer?.updateArrowSide?.(St.Side.BOTTOM);
            });
        }
    }

    fit(room) {
        for (const group of [this.status, this.clock, this.left, this.extras, this.meters]) {
            const width = group.get_preferred_width(-1)[1];
            group.visible = width <= room;
            if (group.visible)
                room -= width;
        }
        return room;
    }

    hit(target) {
        for (const [actor, entry] of this.entries) {
            if (actor === target || actor.contains(target))
                return entry;
        }
        return null;
    }

    activate(entry) {
        if (![...this.entries.values()].includes(entry))
            return;
        if (entry.role === 'activities')
            Main.overview.toggle();
        else if (entry.indicator?.reactive)
            entry.indicator.menu?.toggle();
    }

    get open() {
        return [...this.entries.values()].some(e => e.indicator?.menu?.isOpen);
    }

    stopUpdates() {
        this.dead = true;
        if (this.idle)
            GLib.Source.remove(this.idle);
        this.idle = 0;
    }

    destroy() {
        this.stopUpdates();
        for (const [source, id] of this.signals)
            source.disconnect(id);
        for (const [actor, entry] of this.entries) {
            actor.disconnect(entry.destroy);
            const menu = entry.indicator?.menu;
            if (menu?.isOpen)
                menu.close({animate: false});
            menu?._boxPointer?.updateArrowSide?.(entry.side);
            actor.get_parent()?.remove_child(actor);
            entry.source.insert_child_at_index(actor, Math.min(entry.index, entry.source.get_n_children()));
        }
        this.entries.clear();
        this.box.height = this.height;
        Main.panel.visible = this.visible;
    }
}
