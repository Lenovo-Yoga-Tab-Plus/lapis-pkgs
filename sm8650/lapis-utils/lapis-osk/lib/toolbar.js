import Clutter from 'gi://Clutter';
import St from 'gi://St';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as Keyboard from 'resource:///org/gnome/shell/ui/keyboard.js';
import {InjectionManager} from 'resource:///org/gnome/shell/extensions/extension.js';
import {getInputSourceManager} from 'resource:///org/gnome/shell/ui/status/keyboard.js';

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

        const editing = new St.BoxLayout({style_class: 'lapis-toolbar-group'});
        this._actor.add_child(editing);
        const pasteBtn = makeIconButton('edit-paste-symbolic', 'Paste');
        pasteBtn.connect('clicked', () => this._pasteClipboard());
        editing.add_child(pasteBtn);

        this._emojiBtn = makeIconButton('face-smile-symbolic', 'Emoji');
        this._emojiBtn.connect('clicked', () => {
            try {
                this._keyboard._toggleEmoji?.();
                this.syncEmojiState();
            } catch (e) {
                console.debug(`lapis-osk: emoji toggle: ${e}`);
            }
        });
        editing.add_child(this._emojiBtn);

        this._langBtn = makeTextButton('', 'Switch language');
        this._langBtn.connect('clicked', () => this._cycleLanguage());
        this._actor.add_child(this._langBtn);

        this._center = new St.Bin({
            x_expand: true,
            clip_to_allocation: true,
            y_align: Clutter.ActorAlign.CENTER,
        });
        this._actor.add_child(this._center);

        const tools = new St.BoxLayout({style_class: 'lapis-toolbar-group'});
        this._actor.add_child(tools);
        this._oneHandedBtn = makeIconButton('go-last-symbolic', 'One-handed mode');
        this._oneHandedBtn.connect('clicked', () => this._cycleOneHanded());
        tools.add_child(this._oneHandedBtn);

        this._settingsBtn = makeIconButton('preferences-system-symbolic', 'Lapis OSK settings');
        this._settingsBtn.connect('clicked', () => this._openPrefs());
        tools.add_child(this._settingsBtn);
        this._sessionId = Main.sessionMode?.connect?.('updated', () => this._syncPrefs()) ?? 0;

        const hideBtn = makeIconButton('go-down-symbolic', 'Hide keyboard');
        hideBtn.add_style_class_name('lapis-hide');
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

    disable(keyboardDestroyed = false) {
        if (!keyboardDestroyed)
            this._placeSuggestions(false);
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
        this._syncPrefs();
        this._syncLanguageLabel();
        this._syncOneHandedIcon();
        this.syncEmojiState();
    }

    // Move the original GNOME strip so candidate callbacks and visibility
    // remain owned by the input method. Restore it before removing our bar.
    _placeSuggestions(inToolbar) {
        const strip = this._keyboard._suggestions;
        const parent = strip?.get_parent();
        if (inToolbar && parent === this._keyboard) {
            this._keyboard.remove_child(strip);
            this._center.set_child(strip);
        } else if (!inToolbar && parent === this._center) {
            this._center.set_child(null);
            this._keyboard.insert_child_at_index(strip, 0);
        }
    }

    _syncPrefs() {
        if (!this._settingsBtn)
            return;
        const locked = Main.sessionMode?.currentMode === 'unlock-dialog';
        const visible = !locked && this._settings.get_boolean('enable-toolbar');
        this._placeSuggestions(visible);
        this._actor.visible = visible;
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

export function installToolbar(extension) {
    const injectionManager = new InjectionManager();
    const entries = new Map();

    const attach = keyboard => {
        if (!keyboard || entries.has(keyboard))
            return;
        const tb = new LapisToolbar(keyboard, extension);
        tb.enable();
        const destroyId = keyboard.connect('destroy', () => {
            tb.disable(true);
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
            injectionManager.clear();
        },
    };
}
