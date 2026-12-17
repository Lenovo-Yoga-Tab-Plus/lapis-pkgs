// SPDX-License-Identifier: GPL-2.0-only
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {quickColumns, quickOrder} from './gestures.js';

export function tileId(item) {
    const icon = item.icon_name || item.iconName || '';
    const title = item.title || item.accessible_name || '';
    return `${icon}|${title}`.slice(0, 80) || 'tile';
}

export function tileLabel(item) {
    return item.title || item.accessible_name || item.icon_name || item.iconName || 'Tile';
}

// Record a tile the first time it is seen. Later span changes are ours.
function naturalSpan(layout, grid, item, memory) {
    if (!memory.has(item)) {
        let span = 1;
        try {
            const value = layout.child_get_property(grid, item, 'column-span');
            span = Number(value?.unpack?.() ?? value) || 1;
        } catch {
            span = 1;
        }
        if (span < 2 && item.has_style_class_name?.('quick-slider'))
            span = 2;
        memory.set(item, span);
    }
    return memory.get(item);
}

export class QuickLayout {
    constructor(settings) {
        this._settings = settings;
        this._spans = new WeakMap();
        this._signals = [];
    }

    _menu() {
        return Main.panel.statusArea.quickSettings?.menu ?? null;
    }

    attach() {
        const menu = this._menu();
        const grid = menu?._grid;
        if (!grid)
            return;
        this._watch(grid, 'child-added', () => this.apply());
        this._watch(menu, 'open-state-changed', () => this.apply());
        this.apply();
    }

    _watch(source, signal, fn) {
        this._signals.push([source, source.connect(signal, fn)]);
    }

    apply() {
        if (this._applying)
            return;
        this._applying = true;
        try {
            this._apply();
        } finally {
            this._applying = false;
        }
    }

    _apply() {
        const menu = this._menu();
        const grid = menu?._grid;
        const layout = grid?.layout_manager;
        if (!grid || !layout?.nColumns)
            return;
        const placeholder = grid.get_first_child();
        const items = [...grid].filter(child => child !== placeholder);
        if (!items.length)
            return;
        const hidden = new Set(this._settings.get_strv('qs-hidden'));
        for (const item of items) {
            const show = !hidden.has(tileId(item));
            if (item.visible !== show)
                item.visible = show;
        }
        const ids = items.map(tileId);
        const ordered = quickOrder(ids, this._settings.get_strv('qs-order'));
        const byId = new Map(items.map(item => [tileId(item), item]));
        let previous = placeholder;
        for (const id of ordered) {
            const item = byId.get(id);
            if (!item)
                continue;
            grid.set_child_above_sibling(item, previous);
            previous = item;
        }
        const columns = quickColumns(this._settings.get_int('qs-columns'));
        const stretch = this._settings.get_boolean('qs-sliders-full');
        for (const item of items) {
            const natural = naturalSpan(layout, grid, item, this._spans);
            const span = stretch && natural > 1 ? columns : Math.min(natural, columns);
            layout.child_set_property(grid, item, 'column-span', span);
        }
        if (layout.nColumns !== columns)
            layout.nColumns = columns;
        layout.layout_changed?.();
        const known = items.map(item => `${tileId(item)}\u001f${tileLabel(item)}`);
        const previousKnown = this._settings.get_strv('qs-known');
        if (known.join('\n') !== previousKnown.join('\n'))
            this._settings.set_strv('qs-known', known);
    }

    restore() {
        for (const [source, id] of this._signals)
            source.disconnect(id);
        this._signals = [];
        const menu = this._menu();
        const grid = menu?._grid;
        const layout = grid?.layout_manager;
        if (!grid || !layout)
            return;
        const placeholder = grid.get_first_child();
        for (const item of [...grid]) {
            if (item === placeholder)
                continue;
            item.visible = true;
            const span = this._spans.get(item);
            if (span)
                layout.child_set_property(grid, item, 'column-span', span);
        }
        layout.nColumns = 2;
        layout.layout_changed?.();
    }
}
