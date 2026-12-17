// SPDX-License-Identifier: GPL-2.0-only
import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import St from 'gi://St';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';

const OSK = 'screen-keyboard-enabled';
const actions = [
    ['Select All', 'edit-select-all', Clutter.KEY_a],
    ['Cut', 'edit-cut', Clutter.KEY_x],
    ['Copy', 'edit-copy', Clutter.KEY_c],
    ['Paste', 'edit-paste', Clutter.KEY_v],
    ['Keyboard', 'input-keyboard', null],
];

export class TextActions {
    constructor(settings, sendKeys) {
        this.settings = settings;
        this.sendKeys = sendKeys;
        this.access = new Gio.Settings({schema_id: 'org.gnome.desktop.a11y.applications'});
        this.button = new St.Button({
            accessible_name: 'Text actions', style_class: 'popup-menu-content lt-text-button',
            child: new St.Icon({icon_name: 'input-keyboard-symbolic', icon_size: 19}),
            can_focus: false, visible: false,
        });
        this.bar = new St.BoxLayout({style_class: 'popup-menu-content lt-text-actions',
            reactive: true, visible: false});
        for (const [label, icon, key] of actions) {
            const box = new St.BoxLayout({orientation: Clutter.Orientation.VERTICAL});
            box.add_child(new St.Icon({icon_name: icon + '-symbolic', icon_size: 17}));
            box.add_child(new St.Label({text: label, x_align: Clutter.ActorAlign.CENTER}));
            const item = new St.Button({accessible_name: label, child: box,
                style_class: 'button lt-text-action', can_focus: false});
            item.connect('clicked', () => {
                const target = this.target;
                this.dismiss();
                if (target !== global.display.focus_window)
                    return;
                if (key === null)
                    this.toggleKeyboard();
                else
                    this.sendKeys(Clutter.KEY_Control_L, key);
            });
            this.bar.add_child(item);
        }
        this.button.connect('clicked', () => this.toggle());
        this.button.connect('touch-event', (_, event) => this.touch(event));
        // Shell can destroy chrome before the last captured stage events.
        this.button.connect('destroy', () => { this.button = null; });
        this.bar.connect('destroy', () => { this.bar = null; });
        Main.layoutManager.addTopChrome(this.button);
        Main.layoutManager.addTopChrome(this.bar);
        // Keep later Shell panels from covering either control. Do not grab
        // input or change the relative order of any other Shell actors.
        Main.layoutManager.uiGroup.connectObject('child-added', (_group, child) => {
            if (child !== this.button && child !== this.bar)
                this.raise();
        }, this.button);
    }

    raise() {
        if (!this.allowed || !this.button || !this.bar)
            return;
        const group = Main.layoutManager.uiGroup;
        if (group.get_last_child() === this.bar && this.bar.get_previous_sibling() === this.button)
            return;
        group.set_child_above_sibling(this.button, null);
        group.set_child_above_sibling(this.bar, null);
    }

    sync(reserved, scale, edge) {
        if (!this.button || !this.bar)
            return;
        const monitor = Main.layoutManager.primaryMonitor;
        this.allowed = !!monitor && this.settings.get_boolean('text-actions') &&
            !Main.sessionMode.isLocked && !Main.sessionMode.isGreeter;
        this.drag = null;
        this.dismiss();
        if (!this.allowed)
            return;
        this.raise();
        const size = 40 * scale;
        this.gap = 8 * scale;
        const margin = 10 * scale;
        const keyboard = Main.keyboard.visible && Main.layoutManager.keyboardIndex === monitor.index
            ? Main.layoutManager.keyboardBox.height : 0;
        const area = edge.inset(monitor, reserved);
        this.bounds = {
            x: area.x + margin, y: area.y + margin,
            width: Math.max(1, area.width - 2 * margin - size),
            height: Math.max(1, area.height - 2 * margin - size - keyboard),
        };
        this.button.set_size(size, size);
        const [x, y] = this.settings.get_value('text-actions-position').deepUnpack();
        this.move(this.bounds.x + x * this.bounds.width, this.bounds.y + y * this.bounds.height);
    }

    move(x, y) {
        const b = this.bounds;
        this.button.set_position(Math.round(Math.clamp(x, b.x, b.x + b.width)),
            Math.round(Math.clamp(y, b.y, b.y + b.height)));
    }

    touch(event) {
        const [x, y] = event.get_coords();
        const slot = event.get_event_sequence().get_slot();
        const drag = this.drag;
        if (event.type() === Clutter.EventType.TOUCH_BEGIN && !drag)
            this.drag = {x, y, slot, left: this.button.x, top: this.button.y};
        if (!drag || drag.slot !== slot)
            return Clutter.EVENT_STOP;
        const dx = x - drag.x;
        const dy = y - drag.y;
        drag.moved ||= Math.hypot(dx, dy) > this.button.width / 6;
        if (event.type() === Clutter.EventType.TOUCH_CANCEL) {
            this.move(drag.left, drag.top);
            this.drag = null;
        } else if (event.type() === Clutter.EventType.TOUCH_END) {
            this.drag = null;
            if (drag.moved) {
                this.dismiss();
                this.move(drag.left + dx, drag.top + dy);
                const b = this.bounds;
                this.settings.set_value('text-actions-position', new GLib.Variant('(dd)', [
                    (this.button.x - b.x) / b.width, (this.button.y - b.y) / b.height,
                ]));
            } else {
                this.toggle();
            }
        } else if (drag.moved) {
            if (this.bar.visible)
                this.dismiss();
            this.move(drag.left + dx, drag.top + dy);
        }
        return Clutter.EVENT_STOP;
    }

    toggle() {
        if (this.bar.visible)
            this.dismiss();
        else
            this.open();
    }

    open() {
        if (!this.allowed || this.bar.visible)
            return;
        this.target = global.display.focus_window;
        this.raise();
        this.bar.show();
        const b = this.bounds;
        const {x, y, width, height} = this.button;
        const [, , w, h] = this.bar.get_preferred_size();
        const left = x - b.x;
        const right = b.width - left;
        const above = y - b.y;
        const below = b.height - above;
        const side = Math.max(left, right) >= w + this.gap;
        // On narrow displays use the space above or below the button.
        const scale = Math.min(1, (b.width + width) / w, (b.height + height) / h,
            side ? 1 : Math.max(1, Math.max(above, below) - this.gap) / h);
        this.bar.set_scale(scale, scale);
        const bw = Math.ceil(w * scale);
        const bh = Math.ceil(h * scale);
        const px = side
            ? (left > right ? x - this.gap - bw : x + width + this.gap)
            : x + (width - bw) / 2;
        const py = side
            ? y + (height - bh) / 2
            : (above > below ? y - this.gap - bh : y + height + this.gap);
        this.bar.set_position(Math.round(Math.clamp(px, b.x, b.x + b.width + width - bw)),
            Math.round(Math.clamp(py, b.y, b.y + b.height + height - bh)));
    }

    outside(event) {
        if (!this.bar?.visible || !this.button)
            return;
        if (event.type() === Clutter.EventType.TOUCH_BEGIN || event.type() === Clutter.EventType.BUTTON_PRESS) {
            const actor = global.stage.get_event_actor(event);
            if (!actor || (!this.bar.contains(actor) && !this.button.contains(actor)))
                this.dismiss();
        }
    }

    dismiss() {
        this.target = null;
        this.bar?.hide();
        if (this.button)
            this.button.visible = this.allowed;
    }

    toggleKeyboard() {
        if (Main.keyboard.visible) {
            Main.keyboard.close();
            return;
        }
        if (!Main.keyboard.keyboardActor && !this.access.get_boolean(OSK)) {
            this.previous = this.access.get_user_value(OSK);
            this.temporary = this.access.set_boolean(OSK, true);
        }
        if (Main.keyboard.keyboardActor) {
            Main.layoutManager.keyboardIndex = Main.layoutManager.primaryIndex;
            Main.keyboard.keyboardActor.open(true);
        } else {
            this.restore();
            Main.notify('Lapis Touch', 'Screen keyboard unavailable.');
        }
    }

    keyboardChanged() {
        if (!this.temporary || Main.keyboard.visible || this.timer)
            return;
        // Let the keyboard finish its hide animation before releasing it.
        this.timer = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 500, () => {
            this.timer = 0;
            if (!Main.keyboard.visible)
                this.restore();
            return GLib.SOURCE_REMOVE;
        });
    }

    restore() {
        if (!this.temporary)
            return;
        this.temporary = false;
        if (this.previous)
            this.access.set_value(OSK, this.previous);
        else
            this.access.reset(OSK);
    }

    destroy() {
        if (this.timer)
            GLib.Source.remove(this.timer);
        this.restore();
        this.bar?.destroy();
        this.button?.destroy();
    }
}
