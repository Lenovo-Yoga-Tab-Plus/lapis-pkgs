import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as PopupMenu from 'resource:///org/gnome/shell/ui/popupMenu.js';
import * as QuickSettings from 'resource:///org/gnome/shell/ui/quickSettings.js';

// The torch driver registers the rear pair (flash channels 0 and 3) as
// white:torch; white:flash only exists if the stock flash node is present.
const LED_DIRS = [
    '/sys/class/leds/white:torch',
    '/sys/class/leds/white:flash',
];
const FLASHLIGHT = '/usr/bin/lapis-flashlight';

const LEVELS = [
    [20, 'Low (20%)'],
    [45, 'Medium (45%)'],
    [75, 'High (75%)'],
    [100, 'Maximum (100%)'],
];

const TorchIndicator = GObject.registerClass(
class TorchIndicator extends QuickSettings.SystemIndicator {
    _init() {
        super._init();

        this._lit = false;
        this._percent = 0;
        this._lastLevel = 45;
        this._busy = false;
        this._disposed = false;

        this._toggle = new QuickSettings.QuickMenuToggle({
            title: 'Torch',
            subtitle: 'Off',
            iconName: 'flashlight-off',
            toggleMode: true,
        });
        this._toggle.menu.setHeader('flashlight-on', 'Camera Torch', 'Choose brightness');

        this._levelItems = new Map();
        for (const [level, label] of LEVELS) {
            const item = new PopupMenu.PopupMenuItem(label);
            item.connect('activate', () => this._setLevel(level));
            this._toggle.menu.addMenuItem(item);
            this._levelItems.set(level, item);
        }

        this._toggle.menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());

        this._offItem = new PopupMenu.PopupMenuItem('Turn Off');
        this._offItem.connect('activate', () => this._turnOff());
        this._toggle.menu.addMenuItem(this._offItem);

        this._toggle.connect('clicked', () => this._onClicked());
        this.quickSettingsItems.push(this._toggle);

        this._icon = this._addIndicator();
        this._icon.icon_name = 'flashlight-on';

        this._sync();
        this._timer = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 2, () => {
            this._sync();
            return GLib.SOURCE_CONTINUE;
        });

        Main.panel.statusArea.quickSettings.addExternalIndicator(this);
    }

    _readInt(path) {
        const [, bytes] = Gio.File.new_for_path(path).load_contents(null);
        return parseInt(new TextDecoder().decode(bytes).trim(), 10) || 0;
    }

    _ledState() {
        for (const dir of LED_DIRS) {
            try {
                const value = this._readInt(`${dir}/brightness`);
                const max = this._readInt(`${dir}/max_brightness`) || 1;
                return {
                    lit: value > 0,
                    percent: value > 0 ? Math.max(1, Math.min(100, Math.round(value * 100 / max))) : 0,
                };
            } catch (_e) {
                continue;
            }
        }
        return {lit: false, percent: 0};
    }

    _nearestPreset(percent) {
        let best = LEVELS[0][0];
        let bestDist = 999;
        for (const [level] of LEVELS) {
            const dist = Math.abs(level - percent);
            if (dist < bestDist) {
                bestDist = dist;
                best = level;
            }
        }
        return best;
    }

    _sync() {
        if (this._busy || this._disposed)
            return;
        const {lit, percent} = this._ledState();
        this._lit = lit;
        this._percent = percent;
        if (lit && percent > 0)
            this._lastLevel = this._nearestPreset(percent);

        this._icon.visible = lit;
        this._toggle.iconName = lit ? 'flashlight-on' : 'flashlight-off';
        this._toggle.subtitle = lit ? `${percent}%` : 'Off';
        if (this._toggle.checked !== lit)
            this._toggle.checked = lit;

        const activePreset = lit ? this._nearestPreset(percent) : -1;
        for (const [level, item] of this._levelItems.entries()) {
            item.setOrnament(
                level === activePreset
                    ? PopupMenu.Ornament.CHECK
                    : PopupMenu.Ornament.NONE
            );
        }
        this._offItem.setOrnament(
            !lit ? PopupMenu.Ornament.CHECK : PopupMenu.Ornament.NONE
        );
    }

    _onClicked() {
        if (this._busy)
            return;
        if (this._lit)
            this._turnOff();
        else
            this._setLevel(this._lastLevel);
    }

    _setLevel(level) {
        if (this._busy)
            return;
        this._lastLevel = level;
        this._busy = true;
        this._run(['on', String(level)]);
    }

    _turnOff() {
        if (this._busy)
            return;
        this._busy = true;
        this._run(['off']);
    }

    _run(args) {
        try {
            const proc = Gio.Subprocess.new(
                ['pkexec', FLASHLIGHT, ...args],
                Gio.SubprocessFlags.STDOUT_PIPE | Gio.SubprocessFlags.STDERR_PIPE);
            proc.communicate_utf8_async(null, null, (source, result) => {
                try {
                    const [, , stderr] = source.communicate_utf8_finish(result);
                    if (!source.get_successful())
                        log(`torch: ${stderr}`);
                } catch (e) {
                    log(`torch: ${e}`);
                }
                if (this._disposed)
                    return;
                this._busy = false;
                this._sync();
            });
        } catch (e) {
            log(`torch: ${e}`);
            if (!this._disposed) {
                this._busy = false;
                this._sync();
            }
        }
    }

    destroy() {
        this._disposed = true;
        if (this._timer) {
            GLib.source_remove(this._timer);
            this._timer = 0;
        }
        this.quickSettingsItems.forEach(item => item.destroy());
        super.destroy();
    }
});

export default class TorchExtension extends Extension {
    enable() {
        this._indicator = new TorchIndicator();
    }

    disable() {
        this._indicator?.destroy();
        this._indicator = null;
    }
}
