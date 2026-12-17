// SPDX-License-Identifier: GPL-2.0-only
export const HOLD_MS = 450;

// Only the lock screen and explicit app exclusions may remove the grip.
export function dockVisibility({locked, overview, hiddenApp, game, fullscreen, keyboard}) {
    const available = !locked && (overview || !hiddenApp);
    const compact = available && !overview && (game || fullscreen);
    return {available, compact, collapsed: compact && !keyboard};
}

// Preview and release use the same thresholds, in logical pixels.
export function gesture(dx, dy, duration, threshold, excursion) {
    const x = Math.abs(dx);
    const y = Math.abs(dy);
    if (excursion <= 12 && Math.max(x, y) <= 12)
        return duration >= HOLD_MS ? 'hold' : 'tap';
    if (x >= threshold && x > y * 1.25)
        return dx < 0 ? 'left' : 'right';
    if (-dy >= threshold && y > x * 1.25)
        return y >= threshold * 2.5 ? 'far-up' : 'up';
    return null;
}

export const actions = {
    switch: ['Last app', 'focus-windows'],
    overview: ['Overview', 'preferences-desktop-multitasking'],
    apps: ['All apps', 'view-app-grid'],
    keyboard: ['Keyboard', 'input-keyboard'],
    previous: ['Previous space', 'go-previous'],
    next: ['Next space', 'go-next'],
    desktop: ['Show desktop', 'user-desktop'],
    back: ['Back', 'go-previous'],
    touchpad: ['Touchpad', 'input-touchpad'],
    minimize: ['Minimize', 'window-minimize'],
    maximize: ['Maximize', 'window-maximize'],
    calendar: ['Notices', 'preferences-system-notifications'],
    quick: ['Quick settings', 'preferences-system'],
    rotation: ['Lock rotation', 'object-rotate-right'],
    quiet: ['Do not disturb', 'notifications-disabled'],
    capture: ['Screenshot', 'camera-photo'],
    control: ['Lapis', 'preferences-desktop-display'],
    prefs: ['Customize', 'emblem-system'],
    floating: ['Keys', 'input-keyboard'],
    clips: ['Clipboard', 'edit-paste'],
    game: ['Game mode', 'input-gaming'],
    read: ['Reading', 'view-reader'],
    levels: ['Levels', 'audio-volume-high'],
    none: ['No action', 'list-remove'],
};

export function placement(rect, width, height, position, gap) {
    const room = Math.max(0, rect.width - width);
    const inset = Math.min(Math.round(room / 2), gap);
    return [rect.x + [inset, Math.round(room / 2), room - inset][position],
        rect.y + Math.max(0, rect.height - height - gap)];
}

// A page always has room for at least one task between its two arrows.
export function dockPage(pins, tasks, previous, slots, requested) {
    const others = tasks.filter(app => !pins.includes(app));
    const order = [...new Set([...previous.filter(app => others.includes(app)), ...others])];
    const all = [...pins, ...order];
    const paged = all.length > slots;
    const capacity = Math.max(1, paged ? slots - 2 : slots);
    const last = Math.max(0, Math.ceil(all.length / capacity) - 1);
    const page = Math.min(last, Math.max(0, requested));
    return {order, last, page, paged, visible: all.slice(page * capacity, (page + 1) * capacity)};
}

// Compare against the expanded edge even when the dock is collapsed. Otherwise
// resizing a maximized window can repeatedly trigger hide and reveal.
export function meetsDock(rect, dock) {
    return rect.x < dock.x + dock.width && rect.x + rect.width > dock.x &&
        rect.y < dock.y + dock.height && rect.y + rect.height >= dock.y;
}

export function fitAboveDock(rect, top, bottom, resizable) {
    if (rect.y + rect.height <= bottom || bottom <= top)
        return null;
    const height = resizable ? Math.min(rect.height, bottom - top) : rect.height;
    const y = Math.max(top, bottom - height);
    return y === rect.y && height === rect.height ? null : {y, height};
}

// Values below 3 keep GNOME's two columns.
export function quickColumns(columns) {
    if (columns < 3)
        return 2;
    return Math.min(6, columns);
}

// Unknown tiles stay in their original order after the saved sequence.
export function quickOrder(ids, order) {
    const rank = new Map(order.map((id, index) => [id, index]));
    return ids.slice().sort((a, b) => {
        const delta = (rank.get(a) ?? 1e9) - (rank.get(b) ?? 1e9);
        return delta || ids.indexOf(a) - ids.indexOf(b);
    });
}

export function backlightValue({min, max}, percent) {
    return Math.round(min + (max - min) * Math.max(0, Math.min(100, percent)) / 100);
}

export function swipeTarget(key, progress, velocity, age) {
    if (key === 'far-up')
        return 2;
    if (key === 'up' || (age < 100 && velocity > 0.005 && progress > 0.38))
        return 1;
    return 0;
}

// Layout and gesture calculations use the bottom edge as their coordinate
// system. Along the bar is +x, and a swipe inward always has negative y.
export class DockEdge {
    constructor(index) {
        this.name = ['bottom', 'top', 'left', 'right'][index];
        this.vertical = index >= 2;
        this.sign = index === 1 || index === 2 ? -1 : 1;
        this.translation = this.vertical ? 'translation_x' : 'translation_y';
    }

    delta(x, y) {
        return this.vertical ? [y, this.sign * x] : [x, this.sign * y];
    }

    local({x, y, width, height}) {
        if (this.vertical)
            [x, y, width, height] = [y, x, height, width];
        return {x, y: this.sign < 0 ? -y - height : y, width, height};
    }

    screen({x, y, width, height}) {
        if (this.sign < 0)
            y = -y - height;
        return this.vertical ? {x: y, y: x, width: height, height: width} : {x, y, width, height};
    }

    strip(monitor, depth) {
        const m = this.local(monitor);
        return this.screen({...m, y: m.y + m.height - depth, height: depth});
    }

    inset(monitor, depth) {
        const m = this.local(monitor);
        return this.screen({...m, height: m.height - depth});
    }
}
