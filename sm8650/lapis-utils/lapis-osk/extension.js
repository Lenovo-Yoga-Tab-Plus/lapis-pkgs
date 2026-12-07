import Gio from 'gi://Gio';
import {Extension, InjectionManager} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';

import {installLayoutPatches, decorateKeys} from './lib/layout.js';
import {installSizingPatches} from './lib/sizing.js';
import {installToolbar} from './lib/toolbar.js';

const A11Y_SCHEMA = 'org.gnome.desktop.a11y.applications';
const SHOW_KEYBOARD = 'screen-keyboard-enabled';

export default class LapisOskExtension extends Extension {
    enable() {
        this._settings = this.getSettings();
        this._injectionManager = new InjectionManager();
        this._cleanups = [];

        // Layout transformation — installed before any keyboard rebuild.
        installLayoutPatches(this._injectionManager, this._settings);

        // Sizing, theme classes, level reveal + keycap decoration.
        this._cleanups.push(
            installSizingPatches(
                this._injectionManager,
                this._settings,
                keyboard => decorateKeys(keyboard, this._settings)));

        // Top quick-action toolbar strip.
        this._cleanups.push(
            installToolbar(this._injectionManager, this));

        // Optional: force a11y OSK on (off by default so Touchshell can manage it).
        this._a11y = new Gio.Settings({schema_id: A11Y_SCHEMA});
        this._a11yForced = false;
        this._syncA11y();
        this._settings.connectObject(
            'changed::force-enable-a11y-osk', () => this._syncA11y(),
            'changed::layout-style', () => this._rebuildLiveKeyboard(),
            this);

        // Rebuild the live keyboard so layout and theme apply immediately.
        this._rebuildLiveKeyboard();

        console.debug('lapis-osk: enabled');
    }

    disable() {
        this._settings?.disconnectObject(this);

        for (const c of this._cleanups ?? []) {
            try {
                c.destroy?.();
            } catch (e) {
                console.debug(`lapis-osk: cleanup: ${e}`);
            }
        }
        this._cleanups = [];

        this._injectionManager?.clear();
        this._injectionManager = null;

        if (this._a11yForced) {
            try {
                this._a11y.set_boolean(SHOW_KEYBOARD, false);
            } catch {
                // ignore
            }
            this._a11yForced = false;
        }
        this._a11y = null;

        // Strip our style classes and rebuild the stock keyboard if still alive.
        const kb = Main.keyboard?._keyboard;
        if (kb) {
            for (const cls of [
                'lapis-osk',
                'lapis-osk-light',
                'lapis-one-handed-left',
                'lapis-one-handed-right',
                'lapis-layout-full',
                'lapis-layout-samsung',
                'lapis-layout-number-row',
                'lapis-layout-stock',
            ])
                kb.remove_style_class_name(cls);

            for (const child of [...kb.get_children()]) {
                if (child.style_class?.includes('lapis-toolbar') ||
                    child.style_class?.includes('lapis-bottom-spacer'))
                    child.destroy();
            }
            try {
                kb._updateKeys?.();
                kb._relayout?.();
            } catch (e) {
                console.debug(`lapis-osk: restore layout: ${e}`);
            }
        }

        // Let GNOME re-evaluate keyboard enabled state without our _syncEnabled override.
        try {
            Main.keyboard?._syncEnabled?.();
        } catch (e) {
            console.debug(`lapis-osk: resync: ${e}`);
        }

        this._settings = null;
        console.debug('lapis-osk: disabled');
    }

    _syncA11y() {
        if (!this._settings || !this._a11y)
            return;
        const force = this._settings.get_boolean('force-enable-a11y-osk');
        if (force && !this._a11y.get_boolean(SHOW_KEYBOARD)) {
            this._a11y.set_boolean(SHOW_KEYBOARD, true);
            this._a11yForced = true;
        } else if (!force && this._a11yForced) {
            this._a11y.set_boolean(SHOW_KEYBOARD, false);
            this._a11yForced = false;
        }
    }

    _rebuildLiveKeyboard() {
        const kb = Main.keyboard?._keyboard;
        if (!kb)
            return;
        try {
            kb._updateKeys?.();
            kb._relayout?.();
        } catch (e) {
            console.debug(`lapis-osk: rebuild: ${e}`);
        }
    }
}
