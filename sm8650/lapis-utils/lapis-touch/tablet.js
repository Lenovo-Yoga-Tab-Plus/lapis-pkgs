// SPDX-License-Identifier: GPL-2.0-only
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import GdkPixbuf from 'gi://GdkPixbuf';
import Meta from 'gi://Meta';
import St from 'gi://St';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';

import {backlightValue} from './gestures.js';

const display = 'org.gnome.Mutter.DisplayConfig';
const path = '/org/gnome/Mutter/DisplayConfig';
const flags = Gio.DBusProxyFlags.DO_NOT_AUTO_START;

export class Tablet {
    constructor(settings, redraw) {
        this.settings = settings;
        this.redraw = redraw;
        this.cancel = new Gio.Cancellable();
        this.history = [];
        this.serial = 0;
        this.background = new Gio.Settings({schema_id: 'org.gnome.desktop.background'});
        this.appearance = new Gio.Settings({schema_id: 'org.gnome.desktop.interface'});
        this.bgId = this.background.connect('changed', () => this.wallpaper());
        this.darkId = this.appearance.connect('changed::color-scheme', () => this.wallpaper());
        this.wallpaper();
        this.proxy(Gio.DBus.system, 'org.freedesktop.UPower',
            '/org/freedesktop/UPower/devices/DisplayDevice', 'org.freedesktop.UPower.Device', proxy => {
                this.battery = proxy;
                this.batteryId = proxy.connect('g-properties-changed', redraw);
                redraw();
            });
        this.proxy(Gio.DBus.session, display, path, display, proxy => {
            this.screen = proxy;
            this.read(this.reading);
        });
    }

    proxy(bus, name, object, iface, ready) {
        Gio.DBusProxy.new(bus, flags, null, name, object, iface, this.cancel, (_, res) => {
            try {
                const proxy = Gio.DBusProxy.new_finish(res);
                if (!this.cancel.is_cancelled())
                    ready(proxy);
            } catch (error) {
                if (!this.cancel.is_cancelled())
                    console.warn(error.message);
            }
        });
    }

    wallpaper() {
        const token = ++this.serial;
        this.rgb = null;
        if (!this.settings.get_boolean('wallpaper-color'))
            return;
        const dark = this.appearance.get_string('color-scheme') === 'prefer-dark';
        const uri = this.background.get_string(dark ? 'picture-uri-dark' : 'picture-uri');
        if (!uri.startsWith('file:///'))
            return;
        const file = Gio.File.new_for_uri(uri);
        file.read_async(GLib.PRIORITY_LOW, this.cancel, (_, result) => {
            let stream;
            try {
                stream = file.read_finish(result);
            } catch {
                return;
            }
            GdkPixbuf.Pixbuf.new_from_stream_at_scale_async(stream, 1, 1, false, this.cancel, (_, res) => {
                try {
                    const pixel = GdkPixbuf.Pixbuf.new_from_stream_finish(res);
                    if (token === this.serial && !this.cancel.is_cancelled()) {
                        this.rgb = Array.from(pixel.get_pixels().slice(0, 3));
                        this.redraw();
                    }
                } catch {
                    // Unsupported or unavailable wallpaper. Keep the theme color.
                } finally {
                    stream.close_async(GLib.PRIORITY_LOW, null, null);
                }
            });
        });
    }

    sampleGpu() {
        const now = GLib.get_monotonic_time();
        if (!this.settings.get_boolean('adaptive-blur') || now - (this.lastSample ?? 0) < 1000000)
            return;
        this.lastSample = now;
        const values = {};
        for (const key of ['cur_freq', 'max_freq']) {
            const file = Gio.File.new_for_path('/sys/class/devfreq/3d00000.gpu/' + key);
            file.load_contents_async(this.cancel, (_, res) => {
                try {
                    values[key] = Number(new TextDecoder().decode(file.load_contents_finish(res)[1]));
                } catch {
                    return;
                }
                if (!this.cancel.is_cancelled() && values.max_freq && values.cur_freq !== undefined) {
                    this.busy = values.cur_freq >= 0.85 * values.max_freq;
                    this.redraw();
                }
            });
        }
    }

    get light() {
        const [serial, outputs] = this.screen?.get_cached_property('Backlight')?.recursiveUnpack() ?? [];
        const output = outputs?.find(o => o.active && o.max > o.min && o.value >= o.min &&
            /^(DSI|eDP|LVDS)/.test(o.connector));
        return output ? {...output, serial} : null;
    }

    setLight(light, value) {
        if (!light)
            return;
        // Keep writes ordered even if the profile is switched twice before
        // the compositor reports the first change.
        this.screen.call('SetBacklight', new GLib.Variant('(usi)', [light.serial, light.connector, value]),
            Gio.DBusCallFlags.NONE, 2000, null, (proxy, res) => {
                try { proxy.call_finish(res); } catch (error) { console.warn(error.message); }
            });
    }

    read(active) {
        this.reading = active;
        const light = this.light;
        if (active && light) {
            this.before ??= light;
            const target = backlightValue(light, this.settings.get_int('reading-brightness'));
            if (this.target !== target)
                this.setLight(light, target);
            this.target = target;
        } else if (!active && this.before) {
            if (light?.connector === this.before.connector &&
                (light.value === this.target || light.value === this.before.value))
                this.setLight(light, this.before.value);
            this.before = this.target = undefined;
        }
    }

    adjust(volume, delta) {
        if (!volume) {
            const light = this.light;
            if (light) {
                const percent = (light.value-light.min)*100/(light.max-light.min);
                this.setLight(light, backlightValue(light, percent+delta));
            } else {
                Main.notify('Brightness', 'No adjustable internal display found.');
            }
            return;
        }
        try {
            Gio.Subprocess.new(['wpctl', 'set-volume', '-l', '1', '@DEFAULT_AUDIO_SINK@',
                Math.abs(delta) + '%' + (delta > 0 ? '+' : '-')], Gio.SubprocessFlags.NONE);
        } catch (error) {
            Main.notify('Volume', error.message);
        }
    }

    clear() {
        if (this.expiry)
            GLib.Source.remove(this.expiry);
        this.expiry = 0;
        this.history.length = 0;
        this.request = null;
        this.onClear?.();
    }

    clipboard() {
        const selection = global.display.get_selection();
        if (this.ownerId)
            selection.disconnect(this.ownerId);
        this.ownerId = 0;
        this.clear();
        if (!this.settings.get_boolean('clipboard-history') || Main.sessionMode.isLocked)
            return;
        this.ownerId = selection.connect('owner-changed', (_, type, owner) => {
            if (type !== Meta.SelectionType.SELECTION_CLIPBOARD)
                return;
            const token = this.request = {};
            if (!owner)
                return;
            St.Clipboard.get_default().get_text(St.ClipboardType.CLIPBOARD, (_cb, text) => {
                if (this.request !== token || Main.sessionMode.isLocked || !text || text.length > 4096)
                    return;
                this.history = [text, ...this.history.filter(entry => entry !== text)].slice(0, 10);
                if (this.expiry)
                    GLib.Source.remove(this.expiry);
                this.expiry = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT,
                    this.settings.get_int('clip-time') * 60, () => {
                        this.expiry = 0;
                        this.clear();
                        return GLib.SOURCE_REMOVE;
                    });
            });
        });
    }

    destroy() {
        this.cancel.cancel();
        this.read(false);
        if (this.ownerId)
            global.display.get_selection().disconnect(this.ownerId);
        this.clear();
        if (this.battery)
            this.battery.disconnect(this.batteryId);
        this.background.disconnect(this.bgId);
        this.appearance.disconnect(this.darkId);
    }
}
