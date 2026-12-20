import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as Keyboard from 'resource:///org/gnome/shell/ui/keyboard.js';

const INTERFACE_SCHEMA = 'org.gnome.desktop.interface';
const SHOW_KEY = 'screen-keyboard-enabled';

// Wider than any real key-area (width/height). Stock AspectContainer
// letterboxes when the box is wider than _ratio, which crowds keys on tablets.
const FILL_RATIO = 48;

/**
 * Compact sizing, one-handed docking, auto light/dark theming, full-width keys,
 * and safe level reveal.
 *
 * GNOME 51's keyboardBox is a horizontal St.BoxLayout. A keyboard that fails
 * to leave that box on suspend (destroy throws before remove_child, touch
 * mode drops out) keeps its width. The live keyboard is then placed after
 * it, so the OSK starts part-way across the panel and runs off the right edge.
 */
let settlingKeyboardBox = false;

function settleKeyboardBox(keyboard) {
    const box = Main.layoutManager.keyboardBox;
    if (!box || settlingKeyboardBox)
        return;

    settlingKeyboardBox = true;
    try {
        for (const child of [...box.get_children()]) {
            if (child === keyboard)
                continue;
            // Only an unpainted sibling. A painted one is a real second
            // keyboard and removing it would take the keys the user sees.
            const painted = child.visible && child.mapped && child.opacity > 0;
            if (painted || child.name !== 'keyboard') {
                console.debug(`lapis-osk: keyboardBox kept ${child.name || 'unnamed'} w=${child.width}`);
                continue;
            }
            console.debug(`lapis-osk: dropping leftover keyboard w=${child.width}`);
            try {
                child.hide();
                if (child.get_parent() === box)
                    box.remove_child(child);
                child.destroy();
            } catch (e) {
                console.debug(`lapis-osk: drop leftover: ${e}`);
            }
        }
    } finally {
        settlingKeyboardBox = false;
    }

    if (!keyboard)
        return;
    if (keyboard.translation_x)
        keyboard.translation_x = 0;
    if (keyboard.x)
        keyboard.x = 0;
    if (box.translation_x)
        box.translation_x = 0;
}

export function installSizingPatches(injectionManager, settings) {
    const ifaceSettings = new Gio.Settings({schema_id: INTERFACE_SCHEMA});
    const patchedContainers = new Set();
    let patchedProto = null;
    let origAlloc = null;
    let origPrefW = null;
    let origPrefH = null;
    let pinTimeoutId = 0;

    const isLightTheme = () => {
        const theme = settings.get_string('theme-style');
        if (theme === 'lapis-light')
            return true;
        if (theme === 'lapis-dark')
            return false;
        if (theme === 'auto')
            return ifaceSettings.get_string('color-scheme') !== 'prefer-dark';
        return false;
    };

    const applyStyle = keyboard => {
        if (!keyboard)
            return;

        const theme = settings.get_string('theme-style');
        if (theme === 'stock') {
            keyboard.remove_style_class_name('lapis-osk');
            keyboard.remove_style_class_name('lapis-osk-light');
        } else {
            keyboard.add_style_class_name('lapis-osk');
            if (isLightTheme())
                keyboard.add_style_class_name('lapis-osk-light');
            else
                keyboard.remove_style_class_name('lapis-osk-light');
        }

        keyboard.remove_style_class_name('lapis-one-handed-left');
        keyboard.remove_style_class_name('lapis-one-handed-right');
        const mode = settings.get_string('one-handed-mode');
        if (mode === 'left')
            keyboard.add_style_class_name('lapis-one-handed-left');
        else if (mode === 'right')
            keyboard.add_style_class_name('lapis-one-handed-right');

        keyboard.add_style_class_name('lapis-layout-full');
    };

    const installFillAllocate = ac => {
        const proto = Object.getPrototypeOf(ac);
        if (patchedProto === proto)
            return;

        if (typeof proto.vfunc_allocate !== 'function')
            return;

        patchedProto = proto;
        origAlloc = proto.vfunc_allocate;
        origPrefW = proto.vfunc_get_preferred_width;
        origPrefH = proto.vfunc_get_preferred_height;

        // Temporarily override _ratio during allocate so stock AspectContainer
        // fills the full width instead of letterboxing the key grid.
        proto.vfunc_allocate = function (box) {
            if (!this._lapisFill)
                return origAlloc.call(this, box);
            const saved = this._ratio;
            const w = box.get_width();
            const h = box.get_height();
            if (w > 0 && h > 0)
                this._ratio = (w / h) + 1;
            try {
                return origAlloc.call(this, box);
            } finally {
                this._ratio = saved;
            }
        };

        const withNatural = fn => function (size) {
            if (!this._lapisFill || typeof fn !== 'function')
                return fn.call(this, size);
            const saved = this._ratio;
            this._ratio = this._lapisNatural || 2.5;
            try {
                return fn.call(this, size);
            } finally {
                this._ratio = saved;
            }
        };
        if (typeof origPrefW === 'function')
            proto.vfunc_get_preferred_width = withNatural(origPrefW);
        if (typeof origPrefH === 'function')
            proto.vfunc_get_preferred_height = withNatural(origPrefH);
    };

    const applyFillWidth = keyboard => {
        if (!keyboard)
            return;

        const mode = settings.get_string('one-handed-mode');
        const oneHanded = mode === 'left' || mode === 'right';

        keyboard.x_align = oneHanded
            ? (mode === 'left' ? Clutter.ActorAlign.START : Clutter.ActorAlign.END)
            : Clutter.ActorAlign.FILL;
        keyboard.x_expand = true;

        const ac = keyboard._aspectContainer;
        if (!ac)
            return;

        installFillAllocate(ac);
        if (!patchedContainers.has(ac)) {
            patchedContainers.add(ac);
            ac.connect('destroy', () => patchedContainers.delete(ac));
        }

        ac._lapisFill = true;
        ac.x_expand = true;
        ac.x_align = Clutter.ActorAlign.FILL;

        if (ac._ratio > 0 && ac._ratio < 20)
            ac._lapisNatural = ac._ratio;
        if (ac._ratio === FILL_RATIO)
            return;
        ac._ratio = FILL_RATIO;
        ac.queue_relayout();
    };

    const pinKeyboard = keyboard => {
        try {
            if (!keyboard?.get_parent?.() || keyboard.in_destruction)
                return;
            if (!keyboard._keyboardVisible || keyboard._gestureInProgress)
                return;
            if (!(keyboard.height > 0))
                return;
            keyboard.remove_transition('translation-y');
            keyboard.translation_y = -keyboard.height;
            keyboard.opacity = 255;
        } catch {
            // already destroyed
        }
    };

    const clearPinTimer = () => {
        if (pinTimeoutId) {
            GLib.Source.remove(pinTimeoutId);
            pinTimeoutId = 0;
        }
    };

    const pinAfterShow = keyboard => {
        clearPinTimer();
        pinTimeoutId = GLib.timeout_add(
            GLib.PRIORITY_DEFAULT,
            Keyboard.KEYBOARD_ANIMATION_TIME + 40,
            () => {
                pinTimeoutId = 0;
                pinKeyboard(keyboard);
                return GLib.SOURCE_REMOVE;
            });
    };

    injectionManager.overrideMethod(
        Keyboard.Keyboard.prototype,
        '_onDestroy',
        original => {
            return function (...args) {
                const box = Main.layoutManager.keyboardBox;
                try {
                    return original.apply(this, args);
                } finally {
                    // Stock returns before remove_child if the controller
                    // teardown throws, which is what leaves the stale sibling.
                    try {
                        if (box?.contains(this))
                            box.remove_child(this);
                    } catch (e) {
                        console.debug(`lapis-osk: detach keyboard: ${e}`);
                    }
                }
            };
        });

    injectionManager.overrideMethod(
        Keyboard.Keyboard.prototype,
        '_relayout',
        original => {
            return function () {
                settleKeyboardBox(this);
                if (Main.sessionMode?.currentMode === 'unlock-dialog')
                    return original.call(this);

                const monitor = Main.layoutManager.keyboardMonitor;
                const compact = settings.get_boolean('compact-height');
                if (!monitor || !compact) {
                    original.call(this);
                    applyStyle(this);
                    applyFillWidth(this);
                    pinKeyboard(this);
                    return;
                }

                const isLandscape = monitor.width > monitor.height;
                const clampFrac = v => Math.min(0.55, Math.max(0.18, v));
                const portraitFrac = clampFrac(settings.get_double('height-portrait'));
                const landscapeFrac = clampFrac(settings.get_double('height-landscape'));
                const panel = Main.layoutManager.panelBox?.height ?? 0;
                const available = Math.max(160, monitor.height - panel - 8);
                let frac = isLandscape ? landscapeFrac : portraitFrac;

                let width = monitor.width;
                const mode = settings.get_string('one-handed-mode');
                if (mode === 'left' || mode === 'right')
                    width = Math.floor(monitor.width * 0.68);

                this.width = width;
                this.height = Math.round(Math.min(monitor.height * frac, available));
                applyStyle(this);
                applyFillWidth(this);
                pinKeyboard(this);
            };
        });

    // Stock _setActiveLevel hides every page while rebuilding, then shows one.
    // Ensure the requested page is revealed and keycaps are decorated even if
    // an ancillary TouchUp/modifier step threw during stock _setActiveLevel.
    const revealLevel = (keyboard, activeLevel) => {
        const page = keyboard._layers?.[activeLevel];
        if (!page)
            return;
        try {
            if (keyboard._currentPage && keyboard._currentPage !== page)
                keyboard._currentPage.hide();
        } catch {
            keyboard._currentPage = null;
        }
        keyboard._currentPage = page;
        if (!page._lapisDestroyHook) {
            page._lapisDestroyHook = page.connect('destroy', () => {
                if (keyboard._currentPage === page)
                    keyboard._currentPage = null;
            });
        }
        try {
            page.visible = !keyboard._emojiActive;
        } catch (e) {
            console.debug(`lapis-osk: show level: ${e}`);
        }
        try {
            const ratio = page.getRatio();
            if (ratio?.[1] > 0)
                keyboard._aspectContainer?.setRatio?.(ratio[0], ratio[1]);
        } catch (e) {
            console.debug(`lapis-osk: level ratio: ${e}`);
        }
        try {
            applyFillWidth(keyboard);
        } catch (e) {
            console.debug(`lapis-osk: fill-width: ${e}`);
        }
    };

    injectionManager.overrideMethod(
        Keyboard.Keyboard.prototype,
        '_setActiveLevel',
        original => {
            return function (activeLevel) {
                if (Main.sessionMode?.currentMode === 'unlock-dialog')
                    return original.call(this, activeLevel);
                if (this._touchupDead)
                    return undefined;
                try {
                    original.call(this, activeLevel);
                } catch (e) {
                    console.debug(`lapis-osk: level ${activeLevel}: ${e}`);
                }
                revealLevel(this, activeLevel);
                return undefined;
            };
        });

    injectionManager.overrideMethod(
        Keyboard.Keyboard.prototype,
        '_animateShow',
        original => {
            return function (...args) {
                const result = original.apply(this, args);
                pinAfterShow(this);
                return result;
            };
        });

    injectionManager.overrideMethod(
        Keyboard.Keyboard.prototype,
        '_setupKeyboard',
        original => {
            return function (...args) {
                const result = original.apply(this, args);
                if (Main.sessionMode?.currentMode === 'unlock-dialog')
                    return result;
                applyStyle(this);
                applyFillWidth(this);
                return result;
            };
        });

    const onChanged = () => {
        const kb = Main.keyboard?._keyboard;
        if (!kb)
            return;
        applyStyle(kb);
        try {
            kb._relayout?.();
        } catch (e) {
            console.debug(`lapis-osk: relayout: ${e}`);
        }
    };

    const settingIds = [
        'compact-height',
        'height-portrait',
        'height-landscape',
        'one-handed-mode',
        'theme-style',
    ].map(key => settings.connect(`changed::${key}`, onChanged));

    const colorSchemeId = ifaceSettings.connect('changed::color-scheme', onChanged);

    if (Main.keyboard?._keyboard)
        onChanged();

    // A Pogo keyboard clears seat.touch-mode. Do not force the OSK then.
    const seatTouchMode = () => {
        try {
            const seat = (global.stage.context?.get_backend() ?? global.backend).get_default_seat();
            if (seat && typeof seat.get_touch_mode === 'function')
                return seat.get_touch_mode();
        } catch (e) {
            console.debug(`lapis-osk: touch-mode: ${e}`);
        }
        return true;
    };

    const textFocused = () => global.stage?.key_focus instanceof Clutter.Text;

    injectionManager.overrideMethod(
        Keyboard.KeyboardManager.prototype,
        '_syncEnabled',
        original => {
            return function () {
                if (this._lapisInSync)
                    return undefined;
                if (seatTouchMode() === false)
                    return original.call(this);
                const a11y = this._a11yApplicationsSettings;
                const real = a11y.get_boolean.bind(a11y);
                let already = false;
                try {
                    already = real(SHOW_KEY);
                } catch {
                    already = false;
                }
                if (already)
                    return original.call(this);

                a11y.get_boolean = key => (key === SHOW_KEY ? true : real(key));
                this._lapisInSync = true;
                try {
                    return original.call(this);
                } finally {
                    a11y.get_boolean = real;
                    this._lapisInSync = false;
                }
            };
        });

    const holdKeyboard = () => {
        if (seatTouchMode() === false)
            return;
        const km = Main.keyboard;
        if (!km || !textFocused())
            return;
        try {
            km._syncEnabled();
        } catch (e) {
            console.warn(`lapis-osk: sync failed: ${e}`);
        }
        const kb = km._keyboard;
        if (kb && !kb._keyboardVisible) {
            try {
                kb.open(true);
            } catch (e) {
                console.warn(`lapis-osk: open failed: ${e}`);
            }
        }
    };

    const focusId = global.stage.connect('notify::key-focus', holdKeyboard);
    let touchId = 0;
    let touchSeat = null;
    try {
        touchSeat = (global.stage.context?.get_backend() ?? global.backend).get_default_seat();
        touchId = touchSeat.connect('notify::touch-mode', () => {
            if (!touchSeat.get_touch_mode()) {
                try {
                    Main.keyboard?._keyboard?.close?.(true);
                } catch (e) {
                    console.debug(`lapis-osk: close on keyboard: ${e}`);
                }
            }
            try {
                Main.keyboard?._syncEnabled?.();
            } catch (e) {
                console.debug(`lapis-osk: touch-mode sync: ${e}`);
            }
            settleKeyboardBox(Main.keyboard?._keyboard);
        });
    } catch (e) {
        console.debug(`lapis-osk: touch-mode watch: ${e}`);
    }

    // Wake does not always emit monitors-changed, and the lock screen
    // disables this extension, so the sibling is still there on unlock.
    let resumeId = 0;
    let resumeIdleId = 0;
    try {
        resumeId = Gio.DBus.system.signal_subscribe(
            'org.freedesktop.login1',
            'org.freedesktop.login1.Manager',
            'PrepareForSleep',
            '/org/freedesktop/login1',
            null,
            Gio.DBusSignalFlags.NONE,
            (_conn, _sender, _path, _iface, _signal, params) => {
                if (params.get_child_value(0).unpack())
                    return;
                if (resumeIdleId) {
                    GLib.source_remove(resumeIdleId);
                    resumeIdleId = 0;
                }
                resumeIdleId = GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
                    resumeIdleId = 0;
                    try {
                        settleKeyboardBox(Main.keyboard?._keyboard);
                        Main.keyboard?._keyboard?._relayout?.();
                    } catch (e) {
                        console.debug(`lapis-osk: resume relayout: ${e}`);
                    }
                    return GLib.SOURCE_REMOVE;
                });
            });
    } catch (e) {
        console.debug(`lapis-osk: resume watch: ${e}`);
    }

    try {
        const km = Main.keyboard;
        km?._syncEnabled?.();
        settleKeyboardBox(km?._keyboard);
        const kb = km?._keyboard;
        if (kb && !kb._currentPage)
            kb._updateKeys?.();
        // Do not open the keyboard just because the extension loaded:
        // with a text widget focused at login that popped the OSK up
        // unprompted on every login. holdKeyboard still opens it when
        // focus actually moves to a text field during the session.
    } catch (e) {
        console.warn(`lapis-osk: keep-alive: ${e}`);
    }

    return {
        destroy() {
            clearPinTimer();
            if (resumeIdleId) {
                GLib.source_remove(resumeIdleId);
                resumeIdleId = 0;
            }
            if (resumeId) {
                Gio.DBus.system.signal_unsubscribe(resumeId);
                resumeId = 0;
            }
            for (const id of settingIds)
                settings.disconnect(id);
            ifaceSettings.disconnect(colorSchemeId);
            if (focusId)
                global.stage.disconnect(focusId);
            if (touchId && touchSeat)
                touchSeat.disconnect(touchId);

            // Restore AspectContainer prototype and instances cleanly.
            for (const ac of patchedContainers) {
                try {
                    ac._lapisFill = false;
                    if (ac._lapisNatural > 0)
                        ac._ratio = ac._lapisNatural;
                    ac.queue_relayout();
                } catch {
                    // already destroyed
                }
            }
            patchedContainers.clear();

            if (patchedProto) {
                if (origAlloc)
                    patchedProto.vfunc_allocate = origAlloc;
                if (origPrefW)
                    patchedProto.vfunc_get_preferred_width = origPrefW;
                if (origPrefH)
                    patchedProto.vfunc_get_preferred_height = origPrefH;
                patchedProto = null;
            }
        },
    };
}
