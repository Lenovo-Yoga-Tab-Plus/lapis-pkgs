import Clutter from 'gi://Clutter';
import St from 'gi://St';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as Keyboard from 'resource:///org/gnome/shell/ui/keyboard.js';
import {getInputSourceManager} from 'resource:///org/gnome/shell/ui/status/keyboard.js';

const KEYVAL_LEFT = 0xff51;
const KEYVAL_RIGHT = 0xff53;

function makeIconButton(iconName, accessibleName) {
    const btn = new St.Button({
        style_class: 'lapis-toolbar-btn',
        reactive: true,
        can_focus: false,
        track_hover: true,
        accessible_name: accessibleName,
    });
    btn.set_child(new St.Icon({
        icon_name: iconName,
        style_class: 'lapis-toolbar-icon',
    }));
    return btn;
}

function makeTextButton(text, accessibleName) {
    const btn = new St.Button({
        style_class: 'lapis-toolbar-btn lapis-toolbar-pill',
        reactive: true,
        can_focus: false,
        track_hover: true,
        accessible_name: accessibleName,
    });
    btn.set_child(new St.Label({
        text,
        style_class: 'lapis-toolbar-label',
        y_align: Clutter.ActorAlign.CENTER,
    }));
    return btn;
}

export class LapisToolbar {
    constructor(keyboard, extension) {
        this._keyboard = keyboard;
        this._extension = extension;
        this._settings = extension.getSettings();
        this._actor = null;
        this._emojiBtn = null;
        this._langBtn = null;
        this._cursorBox = null;
        this._layoutBtn = null;
        this._oneHandedBtn = null;
        this._clipboard = St.Clipboard.get_default();
        this._settingsChangedId = 0;
        this._ism = null;
        this._ismChangedId = 0;
        this._destroyed = false;
    }

    enable() {
        if (this._actor || this._destroyed)
            return;

        this._actor = new St.BoxLayout({
            style_class: 'lapis-toolbar',
            orientation: Clutter.Orientation.HORIZONTAL,
            x_expand: true,
            x_align: Clutter.ActorAlign.FILL,
            y_align: Clutter.ActorAlign.CENTER,
        });

        const pasteBtn = makeIconButton('edit-paste-symbolic', 'Paste');
        pasteBtn.connect('clicked', () => this._pasteClipboard());
        this._actor.add_child(pasteBtn);

        this._emojiBtn = makeIconButton('face-smile-symbolic', 'Emoji');
        this._emojiBtn.connect('clicked', () => {
            try {
                this._keyboard._toggleEmoji?.();
                this.syncEmojiState();
            } catch (e) {
                console.debug(`lapis-osk: emoji toggle: ${e}`);
            }
        });
        this._actor.add_child(this._emojiBtn);

        this._langBtn = makeTextButton('', 'Switch language');
        this._langBtn.connect('clicked', () => this._cycleLanguage());
        this._actor.add_child(this._langBtn);

        // Quick cursor navigation arrows (shown in compact modes where the
        // grid has no dedicated arrow cluster).
        this._cursorBox = new St.BoxLayout({
            style_class: 'lapis-toolbar-cursor',
            orientation: Clutter.Orientation.HORIZONTAL,
            y_align: Clutter.ActorAlign.CENTER,
        });
        const leftBtn = makeIconButton('go-previous-symbolic', 'Move cursor left');
        leftBtn.connect('clicked', () => this._sendKeyval(KEYVAL_LEFT));
        const rightBtn = makeIconButton('go-next-symbolic', 'Move cursor right');
        rightBtn.connect('clicked', () => this._sendKeyval(KEYVAL_RIGHT));
        this._cursorBox.add_child(leftBtn);
        this._cursorBox.add_child(rightBtn);
        this._actor.add_child(this._cursorBox);

        this._actor.add_child(new St.Widget({
            style_class: 'lapis-toolbar-spacer',
            x_expand: true,
        }));

        this._layoutBtn = makeTextButton('Full', 'Switch keyboard layout');
        this._layoutBtn.connect('clicked', () => this._toggleLayoutMode());
        this._actor.add_child(this._layoutBtn);

        this._oneHandedBtn = makeIconButton('go-last-symbolic', 'One-handed mode');
        this._oneHandedBtn.connect('clicked', () => this._cycleOneHanded());
        this._actor.add_child(this._oneHandedBtn);

        this._settingsBtn = makeIconButton('preferences-system-symbolic', 'Lapis OSK settings');
        this._settingsBtn.connect('clicked', () => this._openPrefs());
        this._actor.add_child(this._settingsBtn);
        this._syncPrefs();
        this._sessionId = Main.sessionMode?.connect?.('updated', () => this._syncPrefs()) ?? 0;

        const hideBtn = makeIconButton('go-down-symbolic', 'Hide keyboard');
        hideBtn.connect('clicked', () => {
            try {
                this._keyboard.close?.(true);
            } catch {
                Main.keyboard.close();
            }
        });
        this._actor.add_child(hideBtn);

        this._keyboard.insert_child_at_index(this._actor, 0);

        try {
            this._ism = getInputSourceManager();
            this._ismChangedId = this._ism.connect(
                'current-source-changed', () => this._syncLanguageLabel());
        } catch (e) {
            console.debug(`lapis-osk: ism connect: ${e}`);
        }

        this._syncAll();
        this._settingsChangedId = this._settings.connect('changed', () => this._syncAll());
    }

    disable() {
        this._destroyed = true;
        if (this._settingsChangedId) {
            this._settings.disconnect(this._settingsChangedId);
            this._settingsChangedId = 0;
        }
        if (this._ism && this._ismChangedId) {
            this._ism.disconnect(this._ismChangedId);
            this._ismChangedId = 0;
        }
        this._ism = null;
        if (this._sessionId && Main.sessionMode)
            Main.sessionMode.disconnect(this._sessionId);
        this._sessionId = 0;
        this._settingsBtn = null;

        const actor = this._actor;
        this._actor = null;
        this._emojiBtn = null;
        this._langBtn = null;
        this._cursorBox = null;
        this._layoutBtn = null;
        this._oneHandedBtn = null;
        if (!actor)
            return;
        try {
            actor.destroy();
        } catch {
            // Keyboard destroy may already have disposed the toolbar actor.
        }
    }

    syncEmojiState() {
        if (!this._emojiBtn)
            return;
        try {
            if (this._keyboard?._emojiActive)
                this._emojiBtn.add_style_pseudo_class('checked');
            else
                this._emojiBtn.remove_style_pseudo_class('checked');
        } catch {
            this._emojiBtn = null;
        }
    }

    _syncAll() {
        this._syncVisibility();
        this._syncLanguageLabel();
        this._syncLayoutButton();
        this._syncOneHandedIcon();
        this.syncEmojiState();
    }

    _syncVisibility() {
        if (!this._actor)
            return;
        try {
            this._actor.visible = this._settings.get_boolean('enable-toolbar');
        } catch {
            this._actor = null;
        }
        this._syncPrefs();
    }

    _syncPrefs() {
        if (!this._settingsBtn)
            return;
        const locked = Main.sessionMode?.currentMode === 'unlock-dialog';
        this._settingsBtn.visible = !locked;
    }

    _syncLanguageLabel() {
        if (!this._langBtn)
            return;
        try {
            const ism = this._ism ?? getInputSourceManager();
            const sources = Object.values(ism.inputSources ?? {});
            const cur = ism.currentSource;
            const code = (cur?.shortName || cur?.id || 'EN').toUpperCase().slice(0, 3);
            const lbl = this._langBtn.get_child();
            if (lbl instanceof St.Label)
                lbl.text = code;
            this._langBtn.visible = sources.length >= 2;
        } catch {
            // ignore
        }
    }

    _syncLayoutButton() {
        if (!this._layoutBtn || !this._cursorBox)
            return;
        try {
            const style = this._settings.get_string('layout-style');
            const isFull = style === 'full';
            this._cursorBox.visible = !isFull;

            const lbl = this._layoutBtn.get_child();
            if (lbl instanceof St.Label)
                lbl.text = isFull ? 'Full' : (style === 'samsung' ? 'Mini' : style === 'number-row' ? '123' : 'Stock');
            if (isFull)
                this._layoutBtn.add_style_pseudo_class('checked');
            else
                this._layoutBtn.remove_style_pseudo_class('checked');
        } catch {
            // ignore
        }
    }

    _syncOneHandedIcon() {
        if (!this._oneHandedBtn)
            return;
        let mode;
        try {
            mode = this._settings.get_string('one-handed-mode');
        } catch {
            return;
        }
        try {
            const icon = this._oneHandedBtn.get_child();
            if (!(icon instanceof St.Icon))
                return;
            if (mode === 'left') {
                icon.icon_name = 'go-first-symbolic';
                this._oneHandedBtn.add_style_pseudo_class('checked');
            } else if (mode === 'right') {
                icon.icon_name = 'go-last-symbolic';
                this._oneHandedBtn.add_style_pseudo_class('checked');
            } else {
                icon.icon_name = 'go-last-symbolic';
                this._oneHandedBtn.remove_style_pseudo_class('checked');
            }
        } catch {
            this._oneHandedBtn = null;
        }
    }

    _toggleLayoutMode() {
        const cur = this._settings.get_string('layout-style');
        this._settings.set_string('layout-style', cur === 'full' ? 'samsung' : 'full');
    }

    _cycleOneHanded() {
        const cur = this._settings.get_string('one-handed-mode');
        const next = cur === 'off' ? 'right' : cur === 'right' ? 'left' : 'off';
        this._settings.set_string('one-handed-mode', next);
    }

    _cycleLanguage() {
        try {
            const ism = this._ism ?? getInputSourceManager();
            const sources = Object.values(ism.inputSources ?? {});
            if (sources.length < 2)
                return;
            const cur = ism.currentSource;
            const idx = sources.indexOf(cur);
            const next = sources[(idx + 1) % sources.length];
            ism.activateInputSource(next, true);
        } catch (e) {
            console.debug(`lapis-osk: language cycle: ${e}`);
        }
    }

    _sendKeyval(keyval) {
        const controller = this._keyboard?._keyboardController;
        if (!controller)
            return;
        try {
            controller.keyvalPress(keyval);
            controller.keyvalRelease(keyval);
        } catch (e) {
            console.debug(`lapis-osk: sendKeyval: ${e}`);
        }
    }

    _openPrefs() {
        try {
            this._extension.openPreferences();
        } catch {
            try {
                Gio.DBus.session.call_sync(
                    'org.gnome.Shell.Extensions',
                    '/org/gnome/Shell/Extensions',
                    'org.gnome.Shell.Extensions',
                    'OpenExtensionPrefs',
                    new GLib.Variant('(ssa{sv})', [this._extension.uuid, '', {}]),
                    null,
                    Gio.DBusCallFlags.NONE,
                    -1,
                    null);
            } catch (e2) {
                console.warn(`lapis-osk: open prefs failed: ${e2}`);
            }
        }
    }

    _pasteClipboard() {
        this._clipboard.get_text(St.ClipboardType.CLIPBOARD, (_clip, text) => {
            if (!text || this._destroyed || !this._keyboard)
                return;
            const controller = this._keyboard._keyboardController;
            if (!controller) {
                try {
                    Main.inputMethod.commit(text);
                } catch (e) {
                    console.debug(`lapis-osk: paste failed: ${e}`);
                }
                return;
            }
            controller.commit(text).catch(e => {
                console.debug(`lapis-osk: paste commit: ${e}`);
            });
        });
    }
}

export function installToolbar(injectionManager, extension) {
    const entries = new Map();

    const attach = keyboard => {
        if (!keyboard || entries.has(keyboard))
            return;
        const tb = new LapisToolbar(keyboard, extension);
        tb.enable();
        const destroyId = keyboard.connect('destroy', () => {
            tb.disable();
            entries.delete(keyboard);
        });
        entries.set(keyboard, {tb, destroyId});
    };

    if (Main.keyboard?._keyboard)
        attach(Main.keyboard._keyboard);

    injectionManager.overrideMethod(
        Keyboard.Keyboard.prototype,
        '_setupKeyboard',
        original => {
            return function (...args) {
                const result = original.apply(this, args);
                try {
                    attach(this);
                } catch (e) {
                    console.warn(`lapis-osk: toolbar attach failed: ${e}`);
                }
                return result;
            };
        });

    injectionManager.overrideMethod(
        Keyboard.Keyboard.prototype,
        '_toggleEmoji',
        original => {
            return function (...args) {
                const result = original.apply(this, args);
                try {
                    entries.get(this)?.tb.syncEmojiState();
                } catch {
                    // ignore
                }
                return result;
            };
        });

    return {
        destroy() {
            for (const [keyboard, {tb, destroyId}] of entries) {
                try {
                    keyboard.disconnect(destroyId);
                } catch {
                    // already disposed
                }
                tb.disable();
            }
            entries.clear();
        },
    };
}
