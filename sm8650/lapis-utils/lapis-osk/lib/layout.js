/**
 * Full PC keyboard for the GNOME OSK: F row, number row, sticky
 * Ctrl/Super/Alt, real Caps Lock, navigation column and inverted-T arrows.
 * Letters come from the active input source's stock layout.
 */
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Clutter from 'gi://Clutter';
import St from 'gi://St';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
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

/* Stock parses keyvals as hex strings and only paints keys it understands. */
const hex = keyval => `0x${keyval.toString(16)}`;

/* A non-character key. `nav` keys keep Shift held so selection can be extended. */
const special = (keyval, face, width = 1, extra = {}) => ({
    keyval: hex(keyval), width, ...face, ...extra,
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

// Keep the same shortcuts by position when Shift or Caps changes the alphabet.
const LETTER_HINTS = ['1234567890-=', '@#$%&-+()/*', '*"\':;!?_,.'];

function letterKey({strings}, hint) {
    const [primary, ...alternates] = strings;
    if (!hint || hint === primary)
        return {strings: [...strings]};
    // Shell consumes the first string on tap and uses the rest for long press.
    return {strings: [primary, hint, ...alternates.filter(s => s !== hint)], hint};
}

function buildLevel(name, source, shifted, caps) {
    const rows = letterRows(source);
    const latin = rows.some(r => r.some(k => /^[a-z]$/i.test(k.strings[0])));
    const [top = [], home = [], bottom = []] = rows.map((r, row) => r
        .filter(k => !(latin && ASCII_PUNCT.has(k.strings[0])))
        .map((key, column) => letterKey(key, LETTER_HINTS[row][column])));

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

    const backspace = {action: 'delete', iconName: 'osk-delete-symbolic', width: 2};
    const numberRow = fit([...pairs(NUMBERS, shifted), backspace], 15, backspace);

    const topRow = [
        special(0xff09, text('Tab'), 1.5),
        ...top,
        ...pairs(latin ? TOP_PUNCT : ['.,'], shifted),
    ];
    fit(topRow, 15, topRow.at(-1));

    const enter = {iconName: 'osk-enter-symbolic', keyval: hex(0xff0d), width: 2};
    const homeRow = fit([
        {action: 'caps', caps: true, label: 'Caps', width: 2, active: caps},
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
    const box = new St.Widget({
        layout_manager: new Clutter.BinLayout(),
        x_expand: true, y_expand: true,
        text_direction: Clutter.TextDirection.LTR,
    });
    box.add_child(new St.Label({
        text: primary, style_class: 'lapis-key-primary',
        x_expand: true, y_expand: true,
        x_align: Clutter.ActorAlign.CENTER, y_align: Clutter.ActorAlign.CENTER,
    }));
    box.add_child(new St.Label({
        text: secondary, style_class: 'lapis-key-secondary',
        x_expand: true, y_expand: true,
        x_align: Clutter.ActorAlign.END, y_align: Clutter.ActorAlign.START,
    }));
    btn.accessible_name = primary;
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
    let repeatBtn = null;
    let repeatDestroyId = 0;

    const clearRepeatDestroy = () => {
        if (repeatBtn && repeatDestroyId) {
            try {
                repeatBtn.disconnect(repeatDestroyId);
            } catch {
                // Already destroyed.
            }
        }
        repeatBtn = null;
        repeatDestroyId = 0;
    };

    const stopRepeat = () => {
        clearRepeatDestroy();
        if (repeatId)
            GLib.source_remove(repeatId);
        repeatId = 0;
    };

    const modifiersDown = keyboard => [...keyboard._modifiers].map(keyval =>
        typeof keyval === 'number' ? keyval : parseInt(keyval, 16));

    /* Stock sends the first tap on release. Repeat only after the key is held. */
    const armRepeat = (keyboard, keyval, button) => {
        stopRepeat();
        repeatBtn = button;
        repeatDestroyId = button.connect('destroy', stopRepeat);
        const mods = modifiersDown(keyboard);
        let count = 0;
        const tick = () => {
            if (++count > 300 || !button.is_mapped() || !button.keyButton.pressed) {
                clearRepeatDestroy();
                repeatId = 0;
                return GLib.SOURCE_REMOVE;
            }
            sendKey(keyboard, keyval, mods);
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
        if (key.nav)
            btn.add_style_class_name('lapis-nav-key');
        if (btn.label === ' ') {
            btn.accessible_name = 'Space';
            btn.set_child(new St.Widget({
                style_class: 'lapis-space-mark',
                x_align: Clutter.ActorAlign.CENTER,
                y_align: Clutter.ActorAlign.CENTER,
            }));
        }
        if (key.action || key.label === 'Tab')
            btn.add_style_class_name('lapis-modifier-key');
        if (key.iconName === 'osk-enter-symbolic')
            btn.add_style_class_name('lapis-enter-key');
        if (key.active)
            btn.add_style_class_name('lapis-caps-on');
        if (key.hint)
            applyDualLabel(btn, btn.label || key.hint, key.hint);

        if (key.caps) {
            button.connect('released', () => {
                keyboard._lapisCaps = !keyboard._lapisCaps;
                keyboard._latched = false;
                keyboard._setActiveLevel(shifted ? 'shift' : 'default');
            });
        } else if (key.keyval && !key.action) {
            const keyval = parseInt(key.keyval, 16);
            btn.connect('notify::pressed', () => {
                if (btn.pressed)
                    armRepeat(keyboard, keyval, button);
                else
                    stopRepeat();
            });
        } else if (key.keyval === SUPER) {
            // Runs after the stock toggle: a second tap sends Super on its own.
            button.connect('released', () => {
                if (!keyboard._modifiers.has(SUPER))
                    sendKey(keyboard, parseInt(SUPER, 16), []);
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

            // The lock screen only needs the stock keyboard. Building the
            // full PC layout there is what makes the shield heavy after wake.
            if (Main.sessionMode?.currentMode === 'unlock-dialog') {
                this._lapisCaps = false;
                this._modifiers?.clear();
                this._modifierKeys = new Map();
                return original.call(this, groupName, purpose);
            }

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

            // Shell keeps KeyContainer private. Reuse its native grid and key
            // handling without intercepting file reads elsewhere in Shell.
            if (!this._layers || !Object.keys(this._layers).length)
                original.call(this, groupName, purpose);
            const Container = Object.values(this._layers ?? {})[0]?.constructor;
            const layout = new Clutter.Actor({
                layout_manager: new Clutter.BinLayout(), x_expand: true, y_expand: true,
            });
            const layers = {};
            try {
                this._emojiVisible = this._shouldShowEmoji();
                this._modifierKeys.clear();
                for (const {level, mode, rows} of model.levels) {
                    const page = new Container();
                    layout.add_child(page);
                    page.shiftKeys = [];
                    page.mode = mode;
                    for (const row of rows) {
                        page.appendRow();
                        this._addRowKeys(row, page, this._emojiVisible);
                    }
                    layers[level] = page;
                    page.hide();
                }
                this._aspectContainer.add_child(layout);
            } catch (e) {
                layout.destroy();
                this._modifierKeys.clear();
                console.warn(`lapis-osk: using system layout: ${e}`);
                return original.call(this, groupName, purpose);
            }
            this._currentLayout?.destroy();
            this._currentLayout = layout;
            this._layers = layers;

            for (const {level, rows} of model.levels) {
                const buttons = this._layers[level]?.get_children() ?? [];
                rows.flat().forEach((key, i) => {
                    if (!buttons[i])
                        return;
                    try {
                        wireKey(this, level, key, buttons[i]);
                    } catch (e) {
                        console.warn(`lapis-osk: key wiring failed: ${e}`);
                    }
                });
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
                if (this._modifierKeys?.has(keyval))
                    this._setModifierEnabled(keyval, true);
            }
        });

    injectionManager.overrideMethod(proto, '_updateLevelFromHints',
        original => function (userInput) {
            if (userInput && !this._latched && this._lapisCaps &&
                this._currentPage === this._layers?.capsshift)
                return this._setActiveLevel('default');
            // During preedit the client still reports the position before
            // the word. Shell's pending context listener would treat every
            // letter there as the start of the same word or sentence.
            const hints = Clutter.InputContentHintFlags;
            const automatic = hints.AUTO_CAPITALIZATION | hints.TITLECASE;
            if ((this._contentHints & automatic) &&
                !(this._contentHints & (hints.UPPERCASE | hints.LOWERCASE)) &&
                Main.inputMethod.hasPreedit?.()) {
                if (this._surroundingTextId) {
                    Main.inputMethod.disconnect(this._surroundingTextId);
                    this._surroundingTextId = 0;
                }
                if (userInput && !this._latched && this._currentPage === this._layers?.shift)
                    this._setActiveLevel('default');
                return;
            }
            return original.call(this, userInput);
        });

    return {destroy: () => injectionManager.clear()};
}
