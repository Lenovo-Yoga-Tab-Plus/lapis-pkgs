/**
 * Full PC keyboard for the GNOME OSK: F row, number row, sticky
 * Ctrl/Super/Alt, real Caps Lock, navigation column and inverted-T arrows.
 * Letters come from the active input source's stock layout.
 */
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Clutter from 'gi://Clutter';
import St from 'gi://St';
import * as Keyboard from 'resource:///org/gnome/shell/ui/keyboard.js';
import {InjectionManager} from 'resource:///org/gnome/shell/extensions/extension.js';

const LAYOUT_URI = 'resource:///org/gnome/shell/osk-layouts/';
const SHIFT_KEYVAL = 0xffe1;
const SUPER = '0xffeb';

const NUMBERS = ['`~', '1!', '2@', '3#', '4$', '5%', '6^', '7&', '8*', '9(', '0)', '-_', '=+'];
const TOP_PUNCT = ['[{', ']}', '\\|'];
const HOME_PUNCT = [';:', '\'"'];
const BOTTOM_PUNCT = [',<', '.>', '/?'];
const ASCII_PUNCT = new Set(NUMBERS.slice(11).concat(TOP_PUNCT, HOME_PUNCT, BOTTOM_PUNCT, '`~').join(''));

const pairs = (list, shifted) => list.map(([a, b]) => ({
    strings: shifted ? [b, a] : [a, b],
    hint: shifted ? a : b,
}));

/* A non-character key. `nav` keys keep Shift held so selection can be extended. */
const special = (keyval, face, width = 1, extra = {}) => ({
    action: 'lapis', send: keyval, width, ...face, ...extra,
});
const text = label => ({label});
const icon = iconName => ({iconName});
const nav = (keyval, face) => special(keyval, face, 1, {nav: true});
const modifier = (keyval, label, width) => ({action: 'modifier', keyval, label, width});

const rowWidth = keys => keys.reduce((sum, k) => sum + (k.width ?? 1), 0);

/* Shrink wide keys (long alphabets), then let `flex` absorb what is left. */
function fit(keys, target, flex) {
    while (rowWidth(keys) > target) {
        const widest = keys.filter(k => k.width > 1).sort((a, b) => b.width - a.width)[0];
        if (!widest)
            break;
        widest.width -= 0.5;
    }
    flex.width = (flex.width ?? 1) + Math.max(0, target - rowWidth(keys));
    return keys;
}

function letterRows(level) {
    return (level?.rows ?? [])
        .map(row => row.filter(k => !k.action && k.strings?.[0] && k.strings[0] !== ' '))
        .filter(row => row.length >= 6)
        .slice(0, 3);
}

function buildLevel(name, source, shifted, caps) {
    const rows = letterRows(source);
    const latin = rows.some(r => r.some(k => /^[a-z]$/i.test(k.strings[0])));
    const [top = [], home = [], bottom = []] = rows.map(r => r
        .filter(k => !(latin && ASCII_PUNCT.has(k.strings[0])))
        .map(k => ({strings: [...k.strings]})));

    const shift = width => ({
        action: 'levelSwitch', iconName: 'osk-shift-symbolic',
        level: shifted ? 'default' : 'shift', width,
    });

    const functionRow = [
        special(0xff1b, text('Esc'), 1, {fn: true}),
        ...Array.from({length: 12}, (_, i) =>
            special(0xffbe + i, text(`F${i + 1}`), 1, {fn: true})),
        special(0xff61, text('PrtSc'), 1, {fn: true}),
        special(0xff63, text('Ins'), 1, {fn: true}),
        special(0xffff, text('Del'), 1, {fn: true}),
    ];

    const backspace = special(0xff08, icon('osk-delete-symbolic'), 2);
    const numberRow = fit([...pairs(NUMBERS, shifted), backspace], 15, backspace);

    const topRow = [
        special(0xff09, text('Tab'), 1.5),
        ...top,
        ...pairs(latin ? TOP_PUNCT : ['.,'], shifted),
    ];
    fit(topRow, 15, topRow.at(-1));

    const enter = special(0xff0d, icon('osk-enter-symbolic'), 2);
    const homeRow = fit([
        {action: 'lapis', caps: true, label: 'Caps', width: 2, active: caps},
        ...home,
        ...latin ? pairs(HOME_PUNCT, shifted) : [],
        enter,
    ], 15, enter);

    const rightShift = shift(1.5);
    const bottomRow = fit([
        shift(2.5),
        ...bottom,
        ...latin || bottom.length <= 7 ? pairs(BOTTOM_PUNCT, shifted) : [],
        rightShift,
    ], 14, rightShift);

    const spaceRow = [
        modifier('0xffe3', 'Ctrl', 1.5),
        modifier(SUPER, 'Super', 1),
        modifier('0xffe9', 'Alt', 1),
        {strings: [' '], width: 6},
        modifier('0xffe9', 'Alt', 1),
        special(0xff67, icon('open-menu-symbolic')),
        modifier('0xffe3', 'Ctrl', 1.5),
    ];

    return {
        level: name,
        mode: shifted ? 'latched' : 'default',
        rows: [
            functionRow,
            [...numberRow, nav(0xff50, text('Home'))],
            [...topRow, nav(0xff55, text('PgUp'))],
            [...homeRow, nav(0xff56, text('PgDn'))],
            [...bottomRow, nav(0xff52, icon('go-up-symbolic')), nav(0xff57, text('End'))],
            [
                ...spaceRow,
                nav(0xff51, icon('go-previous-symbolic')),
                nav(0xff54, icon('go-down-symbolic')),
                nav(0xff53, icon('go-next-symbolic')),
            ],
        ],
    };
}

export function buildPcModel(model) {
    const lower = model.levels.find(l => l.level === 'default');
    const upper = model.levels.find(l => l.level === 'shift') ?? lower;
    return {
        ...model,
        levels: [
            buildLevel('default', lower, false, false),
            buildLevel('shift', upper, true, false),
            buildLevel('caps', upper, false, true),
            buildLevel('capsshift', lower, true, true),
        ],
    };
}

function loadModel(groupName) {
    for (const group of [groupName, groupName.replace(/\+.*/, ''), 'us']) {
        try {
            const file = Gio.File.new_for_uri(`${LAYOUT_URI}${group}.json`);
            const [, contents] = file.load_contents(null);
            return JSON.parse(new TextDecoder().decode(contents));
        } catch {
            // try the next candidate
        }
    }
    return null;
}

function applyDualLabel(btn, primary, secondary) {
    const box = new St.BoxLayout({
        orientation: Clutter.Orientation.VERTICAL,
        x_align: Clutter.ActorAlign.CENTER,
        y_align: Clutter.ActorAlign.CENTER,
        style_class: 'lapis-key-stack',
    });
    for (const [value, style] of [[secondary, 'secondary'], [primary, 'primary']]) {
        box.add_child(new St.Label({
            text: value,
            style_class: `lapis-key-${style}`,
            x_align: Clutter.ActorAlign.CENTER,
        }));
    }
    btn.set_child(box);
}

function sendKey(keyboard, keyval, modifiers) {
    const controller = keyboard._keyboardController;
    for (const m of modifiers)
        controller.keyvalPress(m);
    controller.keyvalPress(keyval);
    controller.keyvalRelease(keyval);
    for (const m of [...modifiers].reverse())
        controller.keyvalRelease(m);
}

export function installLayoutPatches(injectionManager) {
    let repeatId = 0;
    const stopRepeat = () => {
        if (repeatId)
            GLib.source_remove(repeatId);
        repeatId = 0;
    };

    /* Send on press, then auto-repeat like a hardware key. */
    const startRepeat = (keyboard, key, shifted, button) => {
        stopRepeat();
        const mods = [...keyboard._modifiers].map(Number);
        if (shifted)
            mods.push(SHIFT_KEYVAL);
        sendKey(keyboard, key.send, mods);
        keyboard._disableAllModifiers();

        let count = 0;
        const tick = () => {
            // The cap and checks cover a touch that is cancelled without a release.
            if (++count > 300 || !button.is_mapped() ||
                !button.keyButton.has_style_pseudo_class('active')) {
                repeatId = 0;
                return GLib.SOURCE_REMOVE;
            }
            sendKey(keyboard, key.send, mods);
            return GLib.SOURCE_CONTINUE;
        };
        repeatId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 400, () => {
            repeatId = 0;
            if (tick() === GLib.SOURCE_CONTINUE)
                repeatId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 45, tick);
            return GLib.SOURCE_REMOVE;
        });
    };

    const wireKey = (keyboard, level, key, button) => {
        const btn = button.keyButton;
        const shifted = level.endsWith('shift');

        if (key.fn)
            btn.add_style_class_name('lapis-fn-key');
        if (key.action)
            btn.add_style_class_name('lapis-modifier-key');
        if (key.iconName === 'osk-enter-symbolic')
            btn.add_style_class_name('lapis-enter-key');
        if (key.active)
            btn.add_style_class_name('lapis-caps-on');
        if (key.hint)
            applyDualLabel(btn, btn.label, key.hint);

        if (key.caps) {
            button.connect('released', () => {
                keyboard._lapisCaps = !keyboard._lapisCaps;
                keyboard._latched = false;
                keyboard._setActiveLevel(shifted ? 'shift' : 'default');
            });
        } else if (key.send) {
            button.connect('pressed', () => startRepeat(keyboard, key, shifted, button));
            button.connect('released', () => {
                stopRepeat();
                if (!key.nav)
                    keyboard._updateLevelFromHints(true);
            });
        } else if (key.keyval === SUPER) {
            // Runs after the stock toggle: a second tap sends Super on its own.
            button.connect('released', () => {
                if (!keyboard._modifiers.has(SUPER))
                    sendKey(keyboard, Number(SUPER), []);
            });
        }
    };

    injectionManager.overrideMethod(
        Keyboard.Keyboard.prototype,
        '_updateLayout',
        original => function (groupName, purpose) {
            stopRepeat();
            // Stock never forgets destroyed modifier keys across rebuilds.
            this._modifiers?.clear();
            this._modifierKeys = new Map();

            const {InputContentPurpose: P} = Clutter;
            let model = null;
            if (![P.DIGITS, P.NUMBER, P.PHONE].includes(purpose)) {
                try {
                    const stock = loadModel(groupName);
                    model = stock && buildPcModel(stock);
                } catch (e) {
                    console.warn(`lapis-osk: layout build failed: ${e}`);
                }
            }
            if (!model)
                return original.call(this, groupName, purpose);

            const payload = new TextEncoder().encode(JSON.stringify(model));
            const load = Gio.File.prototype.load_contents;
            Gio.File.prototype.load_contents = function (...args) {
                return this.get_uri().startsWith(LAYOUT_URI)
                    ? [true, payload] : load.apply(this, args);
            };
            try {
                original.call(this, groupName, purpose);
            } finally {
                Gio.File.prototype.load_contents = load;
            }

            for (const {level, rows} of model.levels) {
                const buttons = this._layers[level].get_children();
                rows.flat().forEach((key, i) => wireKey(this, level, key, buttons[i]));
            }
            return undefined;
        });

    return {destroy: stopRepeat};
}

/* Install after the sizing patches so they receive the translated level name. */
export function installLevelPatches() {
    // Own manager: one instance cannot unwind two overrides of one method.
    const injectionManager = new InjectionManager();
    const proto = Keyboard.Keyboard.prototype;

    injectionManager.overrideMethod(proto, '_setActiveLevel',
        original => function (level) {
            const caps = {default: 'caps', shift: 'capsshift'}[level];
            const target = this._lapisCaps && this._layers?.[caps] ? caps : level;
            // Stock drops Ctrl/Alt/Super on every level change; keep them.
            const held = [...this._modifiers ?? []];
            original.call(this, target);
            for (const keyval of held) {
                if (this._modifierKeys?.[keyval])
                    this._setModifierEnabled(keyval, true);
            }
        });

    injectionManager.overrideMethod(proto, '_updateLevelFromHints',
        original => function (userInput) {
            if (userInput && !this._latched && this._lapisCaps &&
                this._currentPage === this._layers?.capsshift)
                return this._setActiveLevel('default');
            return original.call(this, userInput);
        });

    return {destroy: () => injectionManager.clear()};
}
