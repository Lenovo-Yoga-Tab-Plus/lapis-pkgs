// SPDX-License-Identifier: GPL-2.0-only
import GLib from 'gi://GLib';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {QuickMenuToggle, QuickSlider, QuickToggle} from 'resource:///org/gnome/shell/ui/quickSettings.js';
import {quickColumns, quickOrder} from './gestures.js';

function legacyId(item) {
    const icon = item.icon_name || item.iconName || '';
    const title = item.title || item.accessible_name || '';
    return (icon + '|' + title).slice(0, 80);
}

function arrange(grid, order) {
    order.forEach((item, index) => {
        if (grid.get_child_at_index(index) !== item)
            grid.set_child_at_index(item, index);
    });
}

function setSpan(grid, item, span) {
    const layout = grid.layout_manager;
    if (layout.get_child_meta(grid, item).columnSpan !== span)
        layout.child_set_property(grid, item, 'column-span', span);
}

export class QuickLayout {
    constructor(settings) {
        this._settings = settings;
        this._records = new Map();
        this._original = [];
    }

    attach() {
        const grid = Main.panel.statusArea.quickSettings?.menu?._grid;
        if (!grid?.layout_manager?.nColumns)
            return;
        this._grid = grid;
        this._columns = grid.layout_manager.nColumns;
        // Shell sets the span only after child-added returns.
        this._signals = [
            grid.connect('child-added', () => this._queue()),
            grid.connect('child-removed', (_grid, item) => {
                if (!this._applying) {
                    this._forget(item);
                    this._queue();
                }
            }),
            grid.connect('destroy', () => {
                this._cancel();
                this._grid = null;
            }),
        ];
        this.apply();
    }

    _queue() {
        if (this._pending || this._applying || !this._grid)
            return;
        this._pending = GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
            this._pending = 0;
            this.apply();
            return GLib.SOURCE_REMOVE;
        });
    }

    _cancel() {
        if (this._pending)
            GLib.Source.remove(this._pending);
        this._pending = 0;
    }

    _forget(item) {
        const record = this._records.get(item);
        if (record?.signal)
            item.disconnect(record.signal);
        if (record?.forced)
            item.visible = true;
        this._records.delete(item);
        this._original = this._original.filter(child => child !== item);
    }

    _remember(item, used) {
        const span = this._grid.layout_manager.get_child_meta(this._grid, item).columnSpan;
        const record = {span};
        this._records.set(item, record);
        if (!(item instanceof QuickToggle || item instanceof QuickMenuToggle || item instanceof QuickSlider))
            return;
        // Titles and icons change with device state. Keep an independent key.
        const type = item.constructor.name;
        let id = type;
        let n = 1;
        while (used.has(id))
            id = type + '#' + ++n;
        used.add(id);
        record.id = id;
        record.label = item.title || type.replace(/(Toggle|Slider|Item)$/, '')
            .replace(/([a-z])([A-Z])/g, '$1 $2');
        if (n > 1)
            record.label += ' (' + n + ')';
        record.signal = item.connect('notify::visible', () => {
            if (record.hidden && item.visible) {
                record.forced = true;
                item.visible = false;
            }
        });
    }

    _readIds(key, tiles) {
        const saved = this._settings.get_strv(key);
        const ids = saved.map(id => {
            if (!id.includes('|'))
                return id;
            const matches = tiles.filter(item => legacyId(item) === id);
            return matches.length === 1 ? this._records.get(matches[0]).id : id;
        });
        if (ids.some((id, i) => id !== saved[i]))
            this._settings.set_strv(key, ids);
        return ids;
    }

    apply() {
        if (!this._grid || this._applying || this._pending)
            return;
        this._applying = true;
        try {
            this._apply();
        } finally {
            this._applying = false;
        }
    }

    _apply() {
        const grid = this._grid;
        const layout = grid.layout_manager;
        const used = new Set([...this._records.values()].map(r => r.id));
        const children = [...grid];
        for (const [index, item] of children.entries()) {
            if (this._records.has(item))
                continue;
            const next = children.slice(index + 1).find(child => this._records.has(child));
            this._original.splice(next ? this._original.indexOf(next) : this._original.length, 0, item);
            this._remember(item, used);
        }

        const tiles = this._original.filter(item => this._records.get(item).id);
        const hidden = new Set(this._readIds('qs-hidden', tiles));
        const order = this._readIds('qs-order', tiles);
        const byId = new Map(tiles.map(item => [this._records.get(item).id, item]));
        const sorted = quickOrder([...byId.keys()], order);
        let i = 0;
        // Leave the header and internal layout actors in their native slots.
        arrange(grid, this._original.map(item =>
            this._records.get(item).id ? byId.get(sorted[i++]) : item));

        const requested = this._settings.get_int('qs-columns');
        const columns = requested ? quickColumns(requested) : this._columns;
        const stretch = this._settings.get_boolean('qs-sliders-full');
        let changed = layout.nColumns !== columns;
        if (changed)
            layout.nColumns = columns;
        for (const [item, record] of this._records) {
            record.hidden = hidden.has(record.id);
            if (record.hidden && item.visible) {
                record.forced = true;
                item.visible = false;
            } else if (!record.hidden && record.forced) {
                record.forced = false;
                item.visible = true;
            }
            const wide = item instanceof QuickSlider ? stretch : record.span > 1;
            const span = wide ? columns : Math.min(record.span, columns);
            if (layout.get_child_meta(grid, item).columnSpan !== span) {
                setSpan(grid, item, span);
                changed = true;
            }
        }
        if (changed)
            layout.layout_changed();
        const known = tiles.map(item => {
            const {id, label} = this._records.get(item);
            return id + '\u001f' + label;
        });
        if (JSON.stringify(known) !== JSON.stringify(this._settings.get_strv('qs-known')))
            this._settings.set_strv('qs-known', known);
    }

    restore() {
        this._cancel();
        const grid = this._grid;
        if (!grid)
            return;
        for (const id of this._signals)
            grid.disconnect(id);
        this._grid = null;
        // An item added just before disable has no saved state yet.
        let i = 0;
        arrange(grid, [...grid].map(item => this._records.has(item) ? this._original[i++] : item));
        for (const [item, record] of this._records) {
            setSpan(grid, item, record.span);
            this._forget(item);
        }
        grid.layout_manager.nColumns = this._columns;
        grid.layout_manager.layout_changed();
    }
}
