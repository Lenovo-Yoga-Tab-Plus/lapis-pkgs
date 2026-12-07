/**
 * Transform stock GNOME OSK layouts for the Lenovo Yoga Tab Plus:
 *  - full: desktop layout with number row, shifted punctuation pairs,
 *    Tab, Caps, Shift, Ctrl, Alt, and 4-way arrows.
 *  - samsung: Gboard/Samsung compact layout with secondary 1-0 digits
 *    (both labeled and available on long-press), backspace on row 3,
 *    and Enter bottom-right.
 *  - number-row: stock layout with a dedicated number row on top.
 *  - stock: stock GNOME layout (theme and toolbar only).
 */

import Gio from 'gi://Gio';
import Clutter from 'gi://Clutter';
import St from 'gi://St';
import * as Keyboard from 'resource:///org/gnome/shell/ui/keyboard.js';

const NUMBER_ROW = [
    {strings: ['1', '¹', '½', '⅓', '¼', '⅛']},
    {strings: ['2', '²', '⅔']},
    {strings: ['3', '³', '¾', '⅜']},
    {strings: ['4', '⁴']},
    {strings: ['5', '⁵']},
    {strings: ['6', '⁶']},
    {strings: ['7', '⁷']},
    {strings: ['8', '⁸']},
    {strings: ['9', '⁹']},
    {strings: ['0', '⁰', 'ⁿ', '∅']},
];

/* QWERTY top-row secondary digits (Samsung / Gboard compact mode). */
const SECONDARY_DIGITS = {
    q: '1', w: '2', e: '3', r: '4', t: '5',
    y: '6', u: '7', i: '8', o: '9', p: '0',
    Q: '1', W: '2', E: '3', R: '4', T: '5',
    Y: '6', U: '7', I: '8', O: '9', P: '0',
};

const NUMBER_PAIRS = [
    ['`', '~'], ['1', '!'], ['2', '@'], ['3', '#'], ['4', '$'],
    ['5', '%'], ['6', '^'], ['7', '&'], ['8', '*'], ['9', '('],
    ['0', ')'], ['-', '_'], ['=', '+'],
];

const TOP_PUNCT_PAIRS = [
    ['[', '{'], [']', '}'], ['\\', '|'],
];

const HOME_PUNCT_PAIRS = [
    [';', ':'], ["'", '"'],
];

const BOTTOM_PUNCT_PAIRS = [
    [',', '<'], ['.', '>'], ['/', '?'],
];

/* Secondary hint lookup for dual-label keycaps in full desktop mode. */
const FULL_SECONDARY = new Map();
for (const [base, alt] of [
    ...NUMBER_PAIRS,
    ...TOP_PUNCT_PAIRS,
    ...HOME_PUNCT_PAIRS,
    ...BOTTOM_PUNCT_PAIRS,
]) {
    FULL_SECONDARY.set(base, alt);
    FULL_SECONDARY.set(alt, base);
}

const ASCII_PUNCT = new Set(Array.from('`-=[]\\;\',./~!@#$%^&*()_+{}|:"<>?'));

const MODIFIER_LABELS = new Set(['Esc', 'Tab', 'Caps', 'Shift', 'Ctrl', 'Alt', '?123', 'ABC']);
const ARROW_ICONS = new Set([
    'go-up-symbolic',
    'go-down-symbolic',
    'go-previous-symbolic',
    'go-next-symbolic',
]);

function loadLayoutJson(groupName) {
    const file = Gio.File.new_for_uri(
        `resource:///org/gnome/shell/osk-layouts/${groupName}.json`);
    const [, contents] = file.load_contents(null);
    return JSON.parse(new TextDecoder().decode(contents));
}

function cloneKey(key) {
    return {
        ...key,
        strings: key.strings ? [...key.strings] : undefined,
    };
}

function cloneRows(rows) {
    return rows.map(row => row.map(cloneKey));
}

function shouldTransform(purpose) {
    return purpose === Clutter.InputContentPurpose.NORMAL ||
        purpose === Clutter.InputContentPurpose.ALPHA ||
        purpose === Clutter.InputContentPurpose.PASSWORD ||
        purpose === Clutter.InputContentPurpose.TERMINAL ||
        purpose === undefined ||
        purpose === null;
}

function rowLooksNumeric(row) {
    if (!row || row.length < 8)
        return false;
    let digits = 0;
    for (const key of row) {
        const s = key.strings?.[0];
        if (s && /^[0-9٠-٩۰-۹]$/.test(s))
            digits++;
    }
    return digits >= 8;
}

function isShiftKey(key) {
    return key.action === 'levelSwitch' &&
        (key.iconName === 'osk-shift-symbolic' ||
         key.iconName === 'osk-caps-lock-symbolic');
}

function isEnterKey(key) {
    return key.keyval === '0xff0d' || key.iconName === 'osk-enter-symbolic';
}

function isSpaceKey(key) {
    return key.strings?.[0] === ' ';
}

function isPunctKey(key, punct) {
    return key.strings?.[0] === punct && !key.action;
}

function makePairKeys(pairs, shifted) {
    return pairs.map(([base, alt]) => ({
        strings: shifted ? [alt, base] : [base, alt],
    }));
}

/**
 * Samsung / Gboard compact alphabetic layout:
 *   [q w e r t y u i o p]          (+ secondary 1-0 labels & long-press subkeys)
 *   [ a s d f g h j k l ]
 *   [shift z x c v b n m  backspace]
 *   [?123  ,  ———space———  .  enter]
 */
function reshapeSamsung(level) {
    if (!level.rows?.length || level.rows.length < 3)
        return;

    if (level.level === 'opt' || level.level === 'opt+shift')
        return;
    if (rowLooksNumeric(level.rows[0]))
        return;

    const rows = cloneRows(level.rows);
    const flat = rows.flat();

    const take = pred => {
        const i = flat.findIndex(pred);
        if (i < 0)
            return null;
        return flat.splice(i, 1)[0];
    };

    const del = take(k => k.action === 'delete') || {
        action: 'delete',
        iconName: 'osk-delete-symbolic',
        width: 1.5,
    };
    const enter = take(k => isEnterKey(k)) || {
        iconName: 'osk-enter-symbolic',
        keyval: '0xff0d',
        width: 1.5,
    };
    enter.width = enter.width ?? 1.5;

    const shiftKeys = [];
    let s;
    while ((s = take(k => isShiftKey(k))))
        shiftKeys.push(s);
    const shift = shiftKeys[0] || {
        action: 'levelSwitch',
        iconName: 'osk-shift-symbolic',
        level: level.level === 'shift' ? 'default' : 'shift',
        width: 1.5,
    };
    shift.width = Math.max(shift.width ?? 1, 1.5);

    const symbols = take(k => k.action === 'levelSwitch') || {
        action: 'levelSwitch',
        label: '?123',
        level: 'opt',
        width: 1.5,
    };
    symbols.width = 1.5;
    if (!symbols.iconName)
        symbols.label = symbols.label || '?123';

    // Emoji, language, and hide live on the toolbar strip.
    take(k => k.action === 'emoji');
    take(k => k.action === 'languageMenu');
    take(k => k.action === 'hide');

    const space = take(k => isSpaceKey(k)) || {strings: [' '], width: 5};
    const comma = take(k => isPunctKey(k, ',')) || {strings: [',']};
    const period = take(k => isPunctKey(k, '.')) || {
        strings: ['.', '?', '!', ',', '-', ':', "'", '@', '#'],
    };

    const letters = flat.filter(k => k.strings?.[0] && k.strings[0] !== ' ');

    const letterCounts = rows.map(r =>
        r.filter(k => k.strings?.[0] && k.strings[0] !== ' ' &&
            !isPunctKey(k, ',') && !isPunctKey(k, '.')).length);
    let n0 = letterCounts[0] || 10;
    let n1 = letterCounts[1] || 9;
    if (n0 + n1 > letters.length) {
        n0 = Math.min(n0, letters.length);
        n1 = Math.min(n1, letters.length - n0);
    }
    const row0 = letters.slice(0, n0).map(cloneKey);
    const row1 = letters.slice(n0, n0 + n1).map(cloneKey);
    const row2Letters = letters.slice(n0 + n1).map(cloneKey);

    for (const key of row0) {
        delete key.leftOffset;
        delete key.width;
        // Inject secondary digit as the primary long-press subkey so
        // holding q..p actually types 1..0 (matching the dual keycap label).
        const base = key.strings?.[0];
        const digit = base ? SECONDARY_DIGITS[base] : null;
        if (digit) {
            const rest = key.strings.slice(1).filter(v => v !== digit);
            key.strings = [base, digit, ...rest];
        }
    }
    for (const key of row1) {
        delete key.leftOffset;
        delete key.width;
    }
    for (const key of row2Letters) {
        delete key.leftOffset;
        delete key.width;
    }

    const target = Math.max(row0.length, row2Letters.length + 2);
    const side = Math.max(1, (target - row2Letters.length) / 2);
    shift.width = side;
    del.width = side;

    symbols.width = side;
    comma.width = 1;
    period.width = 1;
    enter.width = side;
    const used = side + 1 + 1 + side;
    space.width = Math.max(2, target - used);

    if (row1.length > 0 && row1.length < target)
        row1[0].leftOffset = (target - row1.length) / 2;

    const row2 = [shift, ...row2Letters, del];
    const row3 = [symbols, comma, space, period, enter];

    level.rows = [row0, row1, row2, row3];
}

function injectNumberRow(level) {
    if (!level.rows?.length)
        return;
    if (level.level === 'opt' || level.level === 'opt+shift')
        return;
    if (rowLooksNumeric(level.rows[0]))
        return;

    const numbers = cloneRows([NUMBER_ROW])[0];
    const firstRow = level.rows[0];
    const deleteIdx = firstRow.findIndex(k => k.action === 'delete');
    if (deleteIdx >= 0) {
        const deleteKey = firstRow[deleteIdx];
        numbers.push({
            action: 'delete',
            iconName: deleteKey.iconName || 'osk-delete-symbolic',
            width: deleteKey.width ?? 1.5,
        });
        const letters = firstRow.filter((_, i) => i !== deleteIdx);
        const gap = (deleteKey.width ?? 1.5) / 2;
        if (letters.length && gap > 0) {
            letters[0] = {
                ...letters[0],
                leftOffset: (letters[0].leftOffset ?? 0) + gap,
            };
        }
        level.rows[0] = letters;
    }
    level.rows = [numbers, ...level.rows];
}

// GNOME's KeyContainer places keys on a half-key grid (width * 2 truncated).
// Keep widths snapped to 0.5 increments to prevent gaps between columns.
const COLUMN = 0.5;

function snap(n) {
    return Math.round(n / COLUMN) * COLUMN;
}

function rowWidth(keys) {
    return keys.reduce((sum, key) =>
        sum + (key.leftOffset || 0) + (key.width || 1), 0);
}

function stretchKey(keys, target, host) {
    const extra = snap(target) - snap(rowWidth(keys));
    if (extra < COLUMN || !host)
        return keys;
    host.width = snap((host.width || 1) + extra);
    return keys;
}

function stretchRow(keys, target) {
    const host = keys.find(key => key.strings?.[0] === ' ')
        || keys[keys.length - 1];
    return stretchKey(keys, target, host);
}

function spreadRow(keys, target) {
    const extra = snap(target) - snap(rowWidth(keys));
    const hosts = keys.filter(key =>
        !key.action && !key.keyval && key.strings?.[0] !== ' ');
    if (extra < COLUMN)
        return keys;
    if (!hosts.length)
        return stretchKey(keys, target, keys[keys.length - 1]);
    const units = Math.round(extra / COLUMN);
    const base = Math.floor(units / hosts.length);
    let rem = units - base * hosts.length;
    for (const key of hosts) {
        let add = base;
        if (rem > 0) {
            add += 1;
            rem -= 1;
        }
        key.width = snap((key.width || 1) + add * COLUMN);
    }
    return keys;
}

function letterRowsOf(level) {
    const found = [];
    for (const row of level.rows ?? []) {
        const chars = row.filter(key =>
            key.strings?.[0] && key.strings[0] !== ' ' && !key.action);
        if (chars.length >= 6)
            found.push(chars);
    }
    return found.slice(0, 3);
}

/**
 * Desktop keyboard:
 *   Esc ` 1 2 3 4 5 6 7 8 9 0 - =  ⌫
 *   Tab  q w e r t y u i o p [ ] \
 *   Caps  a s d f g h j k l ; ' Enter
 *   Shift  z x c v b n m , . /          ↑
 *   Ctrl Alt ?123 ———space———       ←  ↓  →
 */
function applyFullKeyboard(model) {
    const hasShift = model.levels.some(level => level.level === 'shift');

    for (const level of model.levels) {
        if (level.level !== 'default' && level.level !== 'shift')
            continue;

        const shifted = level.level === 'shift';
        const sourceRows = letterRowsOf(level);
        const latin = sourceRows.some(row =>
            row.some(key => /^[a-z]$/i.test(key.strings?.[0] ?? '')));
        const [top = [], home = [], bottom = []] = sourceRows.map(row =>
            row.filter(key => !(latin && ASCII_PUNCT.has(key.strings[0])))
                .map(key => {
                    const copy = cloneKey(key);
                    delete copy.width;
                    delete copy.leftOffset;
                    return copy;
                }));

        const shiftLevel = shifted ? 'default' : (hasShift ? 'shift' : null);
        const shiftKey = shiftLevel
            ? {action: 'levelSwitch', iconName: 'osk-shift-symbolic', level: shiftLevel, width: 2}
            : {label: 'Shift', keyval: '0xffe1', width: 2};

        const numbers = makePairKeys(NUMBER_PAIRS, shifted);
        const topPunct = latin ? makePairKeys(TOP_PUNCT_PAIRS, shifted) : [];
        const homePunct = latin ? makePairKeys(HOME_PUNCT_PAIRS, shifted) : [];
        const bottomPunct = latin ? makePairKeys(BOTTOM_PUNCT_PAIRS, shifted) : [];

        const shiftBody = [
            {...shiftKey},
            ...bottom,
            ...bottomPunct,
        ];
        const bottomBody = [
            {action: 'modifier', keyval: '0xffe3', label: 'Ctrl', width: 1.5},
            {action: 'modifier', keyval: '0xffe9', label: 'Alt', width: 1.5},
            {action: 'levelSwitch', label: '?123', level: 'opt', width: 1.5},
            {strings: [' '], width: 5},
        ];
        const upperRows = [
            [
                {label: 'Esc', keyval: '0xff1b'},
                ...numbers,
                {action: 'delete', iconName: 'osk-delete-symbolic', width: 1.5},
            ],
            [
                {label: 'Tab', keyval: '0xff09', width: 1.5},
                ...top,
                ...topPunct,
            ],
            [
                {label: 'Caps', keyval: '0xffe5', width: 1.5},
                ...home,
                ...homePunct,
                {iconName: 'osk-enter-symbolic', keyval: '0xff0d', width: 2},
            ],
        ];

        const bodyTarget = snap(Math.max(
            ...upperRows.map(rowWidth),
            rowWidth(shiftBody),
            rowWidth(bottomBody)));
        const target = bodyTarget + 3;
        level.rows = [
            ...upperRows.map(row => spreadRow(row, target)),
            [
                ...spreadRow(shiftBody, bodyTarget + 1),
                {iconName: 'go-up-symbolic', keyval: '0xff52'},
            ],
            [
                ...stretchRow(bottomBody, bodyTarget),
                {iconName: 'go-previous-symbolic', keyval: '0xff51'},
                {iconName: 'go-down-symbolic', keyval: '0xff54'},
                {iconName: 'go-next-symbolic', keyval: '0xff53'},
            ],
        ];
    }
    return model;
}

function transformModel(model, style) {
    if (style === 'full')
        return applyFullKeyboard(model);

    for (const level of model.levels) {
        if (style === 'samsung')
            reshapeSamsung(level);
        else if (style === 'number-row')
            injectNumberRow(level);
    }
    return model;
}

function resolveModel(groupName, purpose) {
    if (purpose === Clutter.InputContentPurpose.DIGITS ||
        purpose === Clutter.InputContentPurpose.NUMBER ||
        purpose === Clutter.InputContentPurpose.PHONE ||
        purpose === Clutter.InputContentPurpose.EMAIL ||
        purpose === Clutter.InputContentPurpose.URL)
        return [null, null];

    let groups = [groupName];
    if (groupName.includes('+'))
        groups.push(groupName.replace(/\+.*/, ''));
    groups.push('us');

    if (purpose === Clutter.InputContentPurpose.TERMINAL)
        groups = groups.map(g => `${g}-extended`);

    for (const group of groups) {
        try {
            return [loadLayoutJson(group), group];
        } catch {
            // fall through
        }
    }
    return [null, null];
}

export function createUpdateLayoutOverride(settings) {
    return function updateLayoutTransformed(originalMethod) {
        return function (groupName, purpose) {
            const style = settings.get_string('layout-style');
            if (style === 'stock' || !shouldTransform(purpose))
                return originalMethod.call(this, groupName, purpose);

            let model;
            let resolvedName;
            try {
                [model, resolvedName] = resolveModel(groupName, purpose);
            } catch (e) {
                console.warn(`lapis-osk: layout load failed, falling back: ${e}`);
                return originalMethod.call(this, groupName, purpose);
            }

            if (!model || !resolvedName)
                return originalMethod.call(this, groupName, purpose);

            try {
                transformModel(model, style);
            } catch (e) {
                console.warn(`lapis-osk: layout transform failed: ${e}`);
                return originalMethod.call(this, groupName, purpose);
            }

            const targetUri =
                `resource:///org/gnome/shell/osk-layouts/${resolvedName}.json`;
            const payload = new TextEncoder().encode(JSON.stringify(model));
            const origLoad = Gio.File.prototype.load_contents;
            Gio.File.prototype.load_contents = function (...args) {
                try {
                    if (this.get_uri?.() === targetUri)
                        return [true, payload];
                } catch {
                    // ignore
                }
                return origLoad.apply(this, args);
            };

            try {
                return originalMethod.call(this, groupName, purpose);
            } finally {
                Gio.File.prototype.load_contents = origLoad;
            }
        };
    };
}

function applyDualLabel(btn, primary, secondary) {
    const box = new St.BoxLayout({
        orientation: Clutter.Orientation.VERTICAL,
        x_expand: false,
        y_expand: false,
        x_align: Clutter.ActorAlign.CENTER,
        y_align: Clutter.ActorAlign.CENTER,
        style_class: 'lapis-key-stack',
    });
    const top = new St.Label({
        text: secondary,
        style_class: 'lapis-key-secondary',
        x_align: Clutter.ActorAlign.CENTER,
    });
    const main = new St.Label({
        text: primary,
        style_class: 'lapis-key-primary',
        x_align: Clutter.ActorAlign.CENTER,
    });
    box.add_child(top);
    box.add_child(main);
    btn.set_label('');
    btn.set_child(box);
    btn.add_style_class_name('lapis-dual-key');
}

/**
 * Tag keys with semantic style classes (Enter accent, modifiers, arrows,
 * numbers) and dual-label keycaps after a level becomes active.
 */
export function decorateKeys(keyboard, settings) {
    const page = keyboard?._currentPage;
    if (!page)
        return;

    const style = settings.get_string('layout-style');
    const digitRe = /^[0-9]$/;

    for (const child of page.get_children()) {
        const btn = child.keyButton;
        if (!btn || btn._lapisDecorated)
            continue;
        btn._lapisDecorated = true;

        const label = btn.label ?? '';
        const iconChild = btn.get_child?.();
        const iconName = iconChild instanceof St.Icon ? iconChild.icon_name : null;

        if (iconName === 'osk-enter-symbolic') {
            btn.add_style_class_name('lapis-enter-key');
            continue;
        }
        if (iconName && ARROW_ICONS.has(iconName)) {
            btn.add_style_class_name('lapis-arrow-key');
            continue;
        }
        if (MODIFIER_LABELS.has(label)) {
            btn.add_style_class_name('lapis-modifier-key');
            continue;
        }
        if (label === ' ') {
            btn.add_style_class_name('lapis-space-key');
            continue;
        }
        if (digitRe.test(label))
            btn.add_style_class_name('lapis-number-key');

        if (style === 'samsung') {
            const secondary = SECONDARY_DIGITS[label];
            if (secondary)
                applyDualLabel(btn, label, secondary);
        } else if (style === 'full') {
            const secondary = FULL_SECONDARY.get(label);
            if (secondary)
                applyDualLabel(btn, label, secondary);
        }
    }
}

export function installLayoutPatches(injectionManager, settings) {
    injectionManager.overrideMethod(
        Keyboard.Keyboard.prototype,
        '_updateLayout',
        createUpdateLayoutOverride(settings));
}
