// SPDX-License-Identifier: GPL-2.0-only
// Coordinates are logical pixels. Decide only on release, never on each motion.
export function gesture(dx, dy, duration, threshold, excursion) {
    const x = Math.abs(dx);
    const y = Math.abs(dy);
    if (excursion <= 12 && Math.max(x, y) <= 12)
        return duration >= 450 ? 'hold' : 'tap';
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
    minimize: ['Minimize', 'window-minimize'],
    maximize: ['Maximize', 'window-maximize'],
    calendar: ['Notices', 'preferences-system-notifications'],
    quick: ['Quick settings', 'preferences-system'],
    rotation: ['Lock rotation', 'object-rotate-right'],
    quiet: ['Do not disturb', 'notifications-disabled'],
    capture: ['Screenshot', 'camera-photo'],
    control: ['Lapis', 'preferences-desktop-display'],
    prefs: ['Customize', 'emblem-system'],
    none: ['No action', 'list-remove'],
};

export function placement(rect, width, height, position, gap) {
    const room = Math.max(0, rect.width - width);
    const inset = Math.min(Math.round(room / 2), gap);
    return [rect.x + [inset, Math.round(room / 2), room - inset][position],
        rect.y + Math.max(0, rect.height - height - gap)];
}
