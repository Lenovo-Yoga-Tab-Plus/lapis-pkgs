import Atspi from 'gi://Atspi';
import Clutter from 'gi://Clutter';
import GLib from 'gi://GLib';
import Meta from 'gi://Meta';
import {FocusCaretTracker} from 'resource:///org/gnome/shell/ui/focusCaretTracker.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';

// XWayland has no Wayland text-input surface. Match the actual touch to
// an accessible editable control, including when it was already focused.
export function installXwayland() {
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
        const states = event.source.get_state_set();
        if (!states.contains(Atspi.StateType.EDITABLE)) {
            if (field && event.source.get_process_id() === focusedX11().get_pid()) {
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
    const touchId = global.stage.connect('captured-event', (_, event) => {
        const type = event.type();
        if (type === Clutter.EventType.TOUCH_BEGIN) {
            tap = null;
            const win = focusedX11();
            const actor = global.stage.get_event_actor(event);
            const [x, y] = event.get_coords();
            touch = !touch && win && actor && win.get_compositor_private()?.contains(actor)
                ? {win, x, y, slot: event.get_event_sequence().get_slot()}
                : null;
        } else if (touch && type === Clutter.EventType.TOUCH_CANCEL) {
            touch = null;
        } else if (touch && (type === Clutter.EventType.TOUCH_UPDATE ||
            type === Clutter.EventType.TOUCH_END)) {
            const [x, y] = event.get_coords();
            if (event.get_event_sequence().get_slot() !== touch.slot ||
                Math.hypot(x - touch.x, y - touch.y) > 12) {
                touch = null;
            } else if (type === Clutter.EventType.TOUCH_END) {
                if (Main.keyboard._seat.get_touch_mode()) {
                    tap = {win: touch.win, x, y, time: GLib.get_monotonic_time()};
                    match();
                }
                touch = null;
            }
        }
        return Clutter.EVENT_PROPAGATE;
    });

    return {
        destroy() {
            global.stage.disconnect(touchId);
            global.display.disconnect(windowId);
            tracker.disconnect(focusId);
            tracker.deregisterFocusListener();
            close();
        },
    };
}
