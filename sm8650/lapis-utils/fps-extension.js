import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';
import St from 'gi://St';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as QuickSettings from 'resource:///org/gnome/shell/ui/quickSettings.js';

const CHARGE = '/usr/bin/lapis-charge';
const WAYDROID = '/usr/bin/waydroid';
const FPS_FILE = '/run/lapis-waydroid-fps';
const MARGIN = 14;

function readText(path, cancellable) {
    return new Promise((resolve, reject) => {
        Gio.File.new_for_path(path).load_contents_async(cancellable, (file, result) => {
            try {
                const [, bytes] = file.load_contents_finish(result);
                resolve(new TextDecoder().decode(bytes).trim());
            } catch (error) {
                reject(error);
            }
        });
    });
}

function pillStyle(color) {
    return `
        background-color: rgba(15, 23, 42, 0.82);
        color: ${color};
        border: 1px solid rgba(255, 255, 255, 0.22);
        border-radius: 999px;
        padding: 4px 12px;
        font-family: monospace;
        font-size: 13pt;
        font-weight: 700;
    `;
}

const FpsIndicator = GObject.registerClass(
class FpsIndicator extends QuickSettings.SystemIndicator {
    _init() {
        super._init();
        this._disposed = false;
        this._busy = false;
        this._active = false;
        this._poll = null;
        this._fastTimer = 0;
        this._slowTimer = 0;
        this._lastColor = null;

        this._pill = new St.Label({
            text: '-- FPS',
            reactive: false,
            can_focus: false,
            visible: false,
            style: pillStyle('#cbd5e1'),
        });
        this._chrome = {trackFullscreen: false, affectsStruts: false};
        Main.layoutManager.addChrome(this._pill, this._chrome);

        this._toggle = new QuickSettings.QuickToggle({
            title: 'Waydroid FPS',
            subtitle: 'Real frame rate',
            iconName: 'utilities-system-monitor-symbolic',
            toggleMode: true,
        });
        this._toggle.visible = Gio.File.new_for_path(WAYDROID).query_exists(null);
        this._toggle.connect('clicked', () => this._onToggle());
        this.quickSettingsItems.push(this._toggle);
        Main.panel.statusArea.quickSettings.addExternalIndicator(this);

        this._monitorsId = Main.layoutManager.connect('monitors-changed', () => this._place());
        this._fullscreenId = global.display.connect('in-fullscreen-changed', () => this._place());
        this._notifySizeId = this._pill.connect('notify::width', () => this._place());

        this._checkState();
        this._slowTimer = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 2, () => {
            if (!this._active)
                this._checkState();
            return GLib.SOURCE_CONTINUE;
        });
    }

    _place() {
        if (this._disposed || !this._pill.visible)
            return;
        const monitor = Main.layoutManager.primaryMonitor;
        if (!monitor)
            return;
        const inFullscreen = global.display.get_monitor_in_fullscreen(monitor.index);
        const topOffset = inFullscreen ? MARGIN : (Main.panel.height || 32) + MARGIN;
        const [, natWidth] = this._pill.get_preferred_width(-1);
        const width = Math.max(natWidth, this._pill.width, 84);
        const x = Math.round(monitor.x + monitor.width - width - MARGIN);
        const y = Math.round(monitor.y + topOffset);
        this._pill.set_position(x, y);
    }

    _setActive(on) {
        if (this._active === on)
            return;
        this._active = on;
        this._toggle.checked = on;
        this._pill.visible = on;
        if (on) {
            this._place();
            if (!this._fastTimer) {
                this._fastTimer = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 500, () => {
                    this._refresh();
                    return GLib.SOURCE_CONTINUE;
                });
            }
        } else if (this._fastTimer) {
            GLib.source_remove(this._fastTimer);
            this._fastTimer = 0;
        }
    }

    _renderValue(raw) {
        let text = '-- FPS';
        let color = '#cbd5e1';
        if (/^\d+$/.test(raw)) {
            const fps = parseInt(raw, 10);
            text = `${fps} FPS`;
            if (fps >= 90)
                color = '#4ade80';
            else if (fps >= 45)
                color = '#facc15';
            else if (fps > 0)
                color = '#f87171';
        } else if (raw === 'stopped') {
            text = 'WD OFF';
        }
        if (this._pill.text !== text)
            this._pill.text = text;
        if (this._lastColor !== color) {
            this._lastColor = color;
            this._pill.style = pillStyle(color);
        }
        this._place();
    }

    _checkState() {
        if (this._disposed || this._busy)
            return;
        const exists = Gio.File.new_for_path(FPS_FILE).query_exists(null);
        this._setActive(exists);
        if (exists)
            this._refresh();
    }

    async _refresh() {
        if (this._disposed || this._poll)
            return;
        const poll = new Gio.Cancellable();
        this._poll = poll;
        try {
            const raw = await readText(FPS_FILE, poll);
            if (poll.is_cancelled() || this._disposed)
                return;
            this._setActive(true);
            this._renderValue(raw);
        } catch (_e) {
            if (!poll.is_cancelled() && !this._disposed)
                this._setActive(false);
        } finally {
            if (this._poll === poll)
                this._poll = null;
        }
    }

    _onToggle() {
        if (this._busy || this._disposed)
            return;
        const want = !this._active;
        this._busy = true;
        this._poll?.cancel();
        this._poll = null;
        try {
            const proc = Gio.Subprocess.new(
                ['pkexec', CHARGE, 'fps', want ? 'on' : 'off'],
                Gio.SubprocessFlags.STDOUT_PIPE | Gio.SubprocessFlags.STDERR_PIPE);
            proc.communicate_utf8_async(null, null, (source, result) => {
                try {
                    const [, , stderr] = source.communicate_utf8_finish(result);
                    if (!source.get_successful())
                        log(`lapis-fps: ${stderr}`);
                } catch (e) {
                    log(`lapis-fps: ${e}`);
                }
                if (this._disposed)
                    return;
                this._busy = false;
                this._checkState();
            });
        } catch (e) {
            log(`lapis-fps: ${e}`);
            this._busy = false;
            this._toggle.checked = this._active;
        }
    }

    destroy() {
        this._disposed = true;
        this._poll?.cancel();
        this._poll = null;
        if (this._fastTimer) {
            GLib.source_remove(this._fastTimer);
            this._fastTimer = 0;
        }
        if (this._slowTimer) {
            GLib.source_remove(this._slowTimer);
            this._slowTimer = 0;
        }
        if (this._monitorsId) {
            Main.layoutManager.disconnect(this._monitorsId);
            this._monitorsId = 0;
        }
        if (this._fullscreenId) {
            global.display.disconnect(this._fullscreenId);
            this._fullscreenId = 0;
        }
        if (this._notifySizeId) {
            this._pill.disconnect(this._notifySizeId);
            this._notifySizeId = 0;
        }
        Main.layoutManager.removeChrome(this._pill);
        this._pill.destroy();
        this.quickSettingsItems.forEach(item => item.destroy());
        super.destroy();
    }
});

export default class FpsExtension extends Extension {
    enable() {
        this._indicator = new FpsIndicator();
    }

    disable() {
        this._indicator?.destroy();
        this._indicator = null;
    }
}
