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

        this._sync();
        this._timer = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 2, () => {
            this._sync();
            return GLib.SOURCE_CONTINUE;
        });

        Main.panel.statusArea.quickSettings.addExternalIndicator(this);
    }

    _sync() {
        if (this._busy)
            return;
        this._run(['status'], (ok, stdout) => {
            if (!ok)
                return;
            const on = String(stdout || '').split('\n')[0].trim() === 'on';
            this._on = on;
            this._icon.visible = on;
            this._toggle.icon_name = on
                ? 'audio-volume-high-symbolic'
                : 'audio-volume-muted-symbolic';
            if (this._toggle.checked !== on)
                this._toggle.checked = on;
        });
    }

    _onClicked() {
        if (this._busy)
            return;
        this._busy = true;
        this._run(['toggle'], () => {
            this._busy = false;
            this._sync();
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
        if (this._timer) {
            GLib.source_remove(this._timer);
            this._timer = 0;
        }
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
