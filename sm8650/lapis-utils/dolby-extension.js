import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as QuickSettings from 'resource:///org/gnome/shell/ui/quickSettings.js';

const DOLBY = '/usr/bin/lapis-dolby';

const DolbyIndicator = GObject.registerClass(
class DolbyIndicator extends QuickSettings.SystemIndicator {
    _init() {
        super._init();

        this._on = false;
        this._busy = false;
        this._disposed = false;
        this._toggle = new QuickSettings.QuickToggle({
            title: 'Dolby',
            icon_name: 'audio-volume-muted-symbolic',
            toggle_mode: true,
        });
        this._toggle.connect('clicked', () => this._onClicked());
        this.quickSettingsItems.push(this._toggle);

        this._icon = this._addIndicator();
        this._icon.icon_name = 'audio-volume-high-symbolic';
        this._icon.visible = false;

        this._watchState();

        Main.panel.statusArea.quickSettings.addExternalIndicator(this);
    }

    _stateFile() {
        const dir = GLib.build_filenamev([GLib.get_user_config_dir(), 'lapis']);
        GLib.mkdir_with_parents(dir, 0o755);
        return Gio.File.new_for_path(GLib.build_filenamev([dir, 'dolby.json']));
    }

    _watchState() {
        const file = this._stateFile();
        this._stateFileObj = file;
        const dir = file.get_parent();
        try {
            this._monitor = dir.monitor_directory(Gio.FileMonitorFlags.NONE, null);
            this._monitor.connect('changed', (_monitor, changed) => {
                if (changed?.get_basename() === 'dolby.json')
                    this._readState();
            });
        } catch (e) {
            log(`dolby: watch ${e}`);
        }
        this._readState();
    }

    _readState() {
        const file = this._stateFileObj || this._stateFile();
        file.load_contents_async(null, (source, result) => {
            let bytes = null;
            try {
                [, bytes] = source.load_contents_finish(result);
            } catch (e) {
                if (this._disposed)
                    return;
                if (!e.matches?.(Gio.IOErrorEnum, Gio.IOErrorEnum.NOT_FOUND))
                    log(`dolby: ${e}`);
                this._setOn(false);
                return;
            }
            if (this._disposed)
                return;
            try {
                const state = JSON.parse(new TextDecoder().decode(bytes));
                this._setOn(state.enabled === true);
            } catch (e) {
                log(`dolby: ${e}`);
                this._setOn(false);
            }
        });
    }

    _setOn(on) {
        this._on = on;
        this._icon.visible = on;
        this._toggle.icon_name = on
            ? 'audio-volume-high-symbolic'
            : 'audio-volume-muted-symbolic';
        if (this._toggle.checked !== on)
            this._toggle.checked = on;
    }

    _onClicked() {
        if (this._busy)
            return;
        this._busy = true;
        this._run(['toggle'], () => {
            this._busy = false;
            this._readState();
        });
    }

    _run(args, done) {
        try {
            const proc = Gio.Subprocess.new(
                [DOLBY, ...args],
                Gio.SubprocessFlags.STDOUT_PIPE | Gio.SubprocessFlags.STDERR_PIPE);
            proc.communicate_utf8_async(null, null, (source, result) => {
                try {
                    // GJS returns [ok, stdout, stderr]. The first value is a
                    // boolean, so reading it as text left the switch off.
                    const [, stdout, stderr] = source.communicate_utf8_finish(result);
                    if (!source.get_successful())
                        log(`dolby: ${stderr}`);
                    done(source.get_successful(), stdout || '');
                } catch (e) {
                    log(`dolby: ${e}`);
                    done(false, '');
                }
            });
        } catch (e) {
            log(`dolby: ${e}`);
            done(false, '');
        }
    }

    destroy() {
        this._disposed = true;
        this._monitor?.cancel();
        this._monitor = null;
        this.quickSettingsItems.forEach(item => item.destroy());
        super.destroy();
    }
});

export default class DolbyExtension extends Extension {
    enable() {
        this._indicator = new DolbyIndicator();
    }

    disable() {
        this._indicator?.destroy();
        this._indicator = null;
    }
}
