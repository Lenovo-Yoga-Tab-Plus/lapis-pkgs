import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as QuickSettings from 'resource:///org/gnome/shell/ui/quickSettings.js';

const CHARGE = '/usr/bin/lapis-charge';
const BATTERY = '/sys/class/power_supply/qcom-battmgr-bat';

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
        this._cabcOn = false;
        this._cabcPath = findCabc();

        this._conservation = new QuickSettings.QuickToggle({
            title: 'Conservation',
            subtitle: '75–80%',
            iconName: 'battery-good-symbolic',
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
        this._cabc.connect('clicked', () => this._onCabc());
        this.quickSettingsItems.push(this._conservation, this._cabc);

        this._sync();
        this._timer = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 3, () => {
            this._sync();
            return GLib.SOURCE_CONTINUE;
        });
        Main.panel.statusArea.quickSettings.addExternalIndicator(this);
    }

    async _sync() {
        if (this._busy || this._disposed || this._poll)
            return;
        // Battery sysfs reads can wait on a remote PMIC. Keep them off the
        // compositor thread and discard stale results after a toggle.
        const poll = new Gio.Cancellable();
        this._poll = poll;
        try {
            if (!this._cabcPath)
                this._cabcPath = findCabc();
            this._cabc.visible = this._cabcPath !== null;
            const [start, end, mode] = await Promise.allSettled([
                readText(`${BATTERY}/charge_control_start_threshold`, poll),
                readText(`${BATTERY}/charge_control_end_threshold`, poll),
                this._cabcPath ? readText(this._cabcPath, poll) : null,
            ]);
            if (poll.is_cancelled() || this._disposed)
                return;
            if (start.status === 'fulfilled' && end.status === 'fulfilled') {
                this._conservationOn = start.value === '75' && end.value === '80';
                this._conservation.checked = this._conservationOn;
            }
            if (mode.status === 'fulfilled' && mode.value !== null) {
                this._cabcOn = mode.value !== '0';
                this._cabc.checked = this._cabcOn;
            }
        } finally {
            if (this._poll === poll)
                this._poll = null;
        }
    }

    _onConservation() {
        this._run(this._conservationOn
            ? ['reset', '--save']
            : ['preset', 'conservation', '--save']);
    }

    _onCabc() {
        if (!this._cabcPath)
            return;
        this._run(['cabc', this._cabcOn ? 'off' : 'ui']);
    }

    _run(args) {
        if (this._busy)
            return;
        this._poll?.cancel();
        this._poll = null;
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
        this._poll?.cancel();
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
