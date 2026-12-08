import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as QuickSettings from 'resource:///org/gnome/shell/ui/quickSettings.js';

const CHARGE = '/usr/bin/lapis-charge';
const BATTERY = '/sys/class/power_supply/qcom-battmgr-bat';

function readText(path) {
    const [, bytes] = Gio.File.new_for_path(path).load_contents(null);
    return new TextDecoder().decode(bytes).trim();
}

function findCabc() {
    const root = Gio.File.new_for_path('/sys/class/backlight');
    try {
        const children = root.enumerate_children('standard::*', Gio.FileQueryInfoFlags.NONE, null);
        let info;
        while ((info = children.next_file(null))) {
            const path = `${root.get_path()}/${info.get_name()}/cabc_mode`;
            if (Gio.File.new_for_path(path).query_exists(null))
                return path;
        }
    } catch (_e) {
        return null;
    }
    return null;
}

const PowerIndicator = GObject.registerClass(
class PowerIndicator extends QuickSettings.SystemIndicator {
    _init() {
        super._init();
        this._disposed = false;
        this._busy = false;
        this._conservationOn = false;
        this._bypassOn = false;
        this._cabcOn = false;
        this._cabcPath = findCabc();

        this._conservation = new QuickSettings.QuickToggle({
            title: 'Conservation',
            subtitle: '75–80%',
            iconName: 'battery-good-symbolic',
            toggleMode: true,
        });
        this._bypass = new QuickSettings.QuickToggle({
            title: 'Bypass charging',
            subtitle: 'Power from USB',
            iconName: 'battery-missing-symbolic',
            toggleMode: true,
        });
        this._cabc = new QuickSettings.QuickToggle({
            title: 'CABC',
            subtitle: 'Content adaptive brightness',
            iconName: 'display-brightness-symbolic',
            toggleMode: true,
        });
        this._cabc.visible = this._cabcPath !== null;

        this._conservation.connect('clicked', () => this._onConservation());
        this._bypass.connect('clicked', () => this._onBypass());
        this._cabc.connect('clicked', () => this._onCabc());
        this.quickSettingsItems.push(this._conservation, this._bypass, this._cabc);

        this._sync();
        this._timer = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 3, () => {
            this._sync();
            return GLib.SOURCE_CONTINUE;
        });
        Main.panel.statusArea.quickSettings.addExternalIndicator(this);
    }

    _sync() {
        if (this._busy || this._disposed)
            return;
        try {
            const start = parseInt(readText(`${BATTERY}/charge_control_start_threshold`), 10);
            const end = parseInt(readText(`${BATTERY}/charge_control_end_threshold`), 10);
            const on = start === 75 && end === 80;
            this._conservationOn = on;
            if (this._conservation.checked !== on)
                this._conservation.checked = on;
        } catch (_e) {
            // sysfs may be unreadable until the helper runs
        }
        try {
            const behaviour = readText(`${BATTERY}/charge_behaviour`);
            const on = behaviour === 'inhibit-charge';
            this._bypassOn = on;
            if (this._bypass.checked !== on)
                this._bypass.checked = on;
        } catch (_e) {
            this._bypass.visible = Gio.File.new_for_path(`${BATTERY}/charge_behaviour`).query_exists(null);
        }
        if (!this._cabcPath)
            this._cabcPath = findCabc();
        this._cabc.visible = this._cabcPath !== null;
        if (!this._cabcPath)
            return;
        try {
            const mode = readText(this._cabcPath);
            const on = mode !== '0';
            this._cabcOn = on;
            if (this._cabc.checked !== on)
                this._cabc.checked = on;
        } catch (_e) {
            // the toggle still writes through lapis-charge
        }
    }

    _onConservation() {
        this._run(this._conservationOn
            ? ['reset', '--save']
            : ['preset', 'conservation', '--save']);
    }

    _onBypass() {
        this._run(['bypass', this._bypassOn ? 'off' : 'on', '--save']);
    }

    _onCabc() {
        if (!this._cabcPath)
            return;
        this._run(['cabc', this._cabcOn ? 'off' : 'ui']);
    }

    _run(args) {
        if (this._busy)
            return;
        this._busy = true;
        try {
            const proc = Gio.Subprocess.new(
                ['pkexec', CHARGE, ...args],
                Gio.SubprocessFlags.STDOUT_PIPE | Gio.SubprocessFlags.STDERR_PIPE);
            proc.communicate_utf8_async(null, null, (source, result) => {
                try {
                    const [, , stderr] = source.communicate_utf8_finish(result);
                    if (!source.get_successful())
                        log(`power: ${stderr}`);
                } catch (e) {
                    log(`power: ${e}`);
                }
                if (this._disposed)
                    return;
                this._busy = false;
                this._sync();
            });
        } catch (e) {
            log(`power: ${e}`);
            this._busy = false;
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

export default class PowerExtension extends Extension {
    enable() {
        this._indicator = new PowerIndicator();
    }

    disable() {
        this._indicator.destroy();
        this._indicator = null;
    }
}
