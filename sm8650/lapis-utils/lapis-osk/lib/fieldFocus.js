import Atspi from 'gi://Atspi';
import Clutter from 'gi://Clutter';
import GLib from 'gi://GLib';
import Meta from 'gi://Meta';
import {FocusCaretTracker} from 'resource:///org/gnome/shell/ui/focusCaretTracker.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';

// XWayland has no Wayland text-input surface. Match the actual touch to
// an accessible editable control, including when it was already focused.
export function installFieldFocus() {
    const tracker = new FocusCaretTracker();
    let field = null;
    let touch = null;
    let tap = null;
    let opened = false;

    function focusedX11() {
        const win = global.display.focus_window;
        return win?.get_client_type() === Meta.WindowClientType.X11 ? win : null;
    }

    function close() {
        if (opened && !Main.inputMethod.currentFocus && !global.stage.key_focus)
            Main.keyboard.close();
        opened = false;
    }

    function match() {
        const win = focusedX11();
        if (!field || !tap || tap.win !== win || Main.overview.visible ||
            Main.sessionMode.isLocked || Main.inputMethod.currentFocus ||
            GLib.get_monotonic_time() - tap.time > 500000)
            return;

        try {
            if (field.get_process_id() !== win.get_pid())
                return;
            const rect = field.get_component_iface()?.get_extents(Atspi.CoordType.SCREEN);
            if (!rect || tap.x < rect.x || tap.y < rect.y ||
                tap.x >= rect.x + rect.width || tap.y >= rect.y + rect.height)
                return;

            tap = null;
            if (!Main.keyboard.visible) {
                Main.keyboard.open(win.get_monitor());
                opened = true;
            }
        } catch {
            // The X client may have closed while its focus event was queued.
            field = null;
        }
    }

    const focusId = tracker.connect('focus-changed', (_, event) => {
        if (!focusedX11() || event.type !== 'object:state-changed:focused')
            return;
        if (!event.detail1) {
            if (field === event.source) {
                field = null;
                close();
            }
            return;
        }
        let states, pid;
        try {
            states = event.source.get_state_set();
            if (!states.contains(Atspi.StateType.EDITABLE)) {
                if (field)
                    pid = event.source.get_process_id();
            }
        } catch {
            return;
        }
        if (!states.contains(Atspi.StateType.EDITABLE)) {
            if (field && pid === focusedX11().get_pid()) {
                field = null;
                close();
            }
            return;
        }
        field = event.source;
        match();
    });
    tracker.registerFocusListener();

    const windowId = global.display.connect('notify::focus-window', () => {
        field = null;
        tap = null;
        close();
    });
    // Some native clients set a Wayland text cursor without asking Shell
    // for the input panel. Pair that signal with a completed touch, in
    // either order. GNOME still owns panel dismissal and text delivery.
    function matchNative() {
        if (!tap?.cursor || tap.win !== global.display.focus_window ||
            !Main.inputMethod.currentFocus || Main.overview.visible ||
            Main.sessionMode.isLocked || Main.keyboard.visible ||
            GLib.get_monotonic_time() - tap.time > 750000)
            return;
        const hints = Main.keyboard._keyboard?._contentHints ?? 0;
        if (hints & Clutter.InputContentHintFlags.INHIBIT_OSK)
            return;
        const {win} = tap;
        tap = null;
        Main.keyboard.open(win.get_monitor());
    }

    const cursorId = Main.inputMethod.connect('cursor-location-changed', (_, rect) => {
        const pending = touch ?? tap;
        if (!pending || !(rect?.get_height?.() ?? rect?.height) || focusedX11() ||
            pending.win !== global.display.focus_window)
            return;
        pending.cursor = true;
        matchNative();
    });
    const touchId = global.stage.connect('captured-event', (_, event) => {
        const type = event.type();
        if (type === Clutter.EventType.TOUCH_BEGIN) {
            tap = null;
            const win = global.display.focus_window;
            const actor = global.stage.get_event_actor(event);
            const [x, y] = event.get_coords();
            const slot = event.get_event_sequence()?.get_slot();
            touch = !touch && win && actor && slot !== undefined &&
                win.get_compositor_private()?.contains(actor)
                ? {win, x, y, slot}
                : null;
        } else if (touch && type === Clutter.EventType.TOUCH_CANCEL) {
            touch = null;
        } else if (touch && (type === Clutter.EventType.TOUCH_UPDATE ||
            type === Clutter.EventType.TOUCH_END)) {
            const [x, y] = event.get_coords();
            if (event.get_event_sequence()?.get_slot() !== touch.slot ||
                Math.hypot(x - touch.x, y - touch.y) > 12) {
                touch = null;
            } else if (type === Clutter.EventType.TOUCH_END) {
                if (Main.keyboard._seat?.get_touch_mode()) {
                    tap = {...touch, x, y, time: GLib.get_monotonic_time()};
                    if (focusedX11())
                        match();
                    else
                        matchNative();
                }
                touch = null;
            }
        }
        return Clutter.EVENT_PROPAGATE;
    });

    return {
        destroy() {
            Main.inputMethod.disconnect(cursorId);
            global.stage.disconnect(touchId);
            global.display.disconnect(windowId);
            tracker.disconnect(focusId);
            tracker.deregisterFocusListener();
            close();
        },
    };
}
