import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';
import Shell from 'gi://Shell';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as PopupMenu from 'resource:///org/gnome/shell/ui/popupMenu.js';
import * as QuickSettings from 'resource:///org/gnome/shell/ui/quickSettings.js';

const DOLBY = '/usr/bin/lapis-dolby';
const DOLBY_SETTINGS = '/usr/bin/lapis-dolby-settings';
const DOLBY_DESKTOP = 'page.lapis.Dolby.desktop';

const PROFILES = [
    ['dynamic', 'Dynamic'],
    ['movie', 'Movie'],
    ['music', 'Music'],
    ['game', 'Game'],
    ['voice', 'Voice'],
];

const ENDPOINTS = {
    speaker: 'Speakers',
    headphone: 'Headphones',
    other: 'External',
};

const DolbyIndicator = GObject.registerClass(
class DolbyIndicator extends QuickSettings.SystemIndicator {
    _init() {
        super._init();

        this._on = false;
        this._profile = 'dynamic';
        this._endpoint = 'speaker';
        this._preset = 'flat';
        this._busy = false;
        this._disposed = false;

        this._toggle = new QuickSettings.QuickMenuToggle({
            title: 'Dolby',
            subtitle: 'Off',
            iconName: 'audio-volume-muted-symbolic',
            toggleMode: true,
        });
        this._toggle.menu.setHeader(
            'audio-volume-high-symbolic',
            'Dolby Audio',
            'Profiles are saved per output'
        );

        this._profileItems = new Map();
        for (const [key, label] of PROFILES) {
            const item = new PopupMenu.PopupMenuItem(label);
            item.connect('activate', () => this._selectProfile(key));
            this._toggle.menu.addMenuItem(item);
            this._profileItems.set(key, item);
        }

        this._toggle.menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());

        this._settingsItem = new PopupMenu.PopupMenuItem('Dolby Settings…');
        this._settingsItem.connect('activate', () => this._openSettings());
        this._toggle.menu.addMenuItem(this._settingsItem);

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
                this._applyState({enabled: false});
                return;
            }
            if (this._disposed)
                return;
            try {
                const state = JSON.parse(new TextDecoder().decode(bytes));
                this._applyState(state);
            } catch (e) {
                log(`dolby: ${e}`);
                this._applyState({enabled: false});
            }
        });
    }

    _profileLabel(key) {
        const match = PROFILES.find(([id]) => id === key);
        return match ? match[1] : 'Dynamic';
    }

    _applyState(state) {
        const on = state?.enabled === true;
        const profile = typeof state?.profile === 'string' ? state.profile : 'dynamic';
        const endpoint = typeof state?.endpoint === 'string' ? state.endpoint : 'speaker';
        const preset = typeof state?.preset === 'string' ? state.preset : 'flat';

        this._on = on;
        this._profile = profile;
        this._endpoint = endpoint;
        this._preset = preset;

        this._icon.visible = on;
        this._toggle.iconName = on
            ? 'audio-volume-high-symbolic'
            : 'audio-volume-muted-symbolic';
        if (this._toggle.checked !== on)
            this._toggle.checked = on;

        const epLabel = ENDPOINTS[endpoint] || 'Output';
        this._toggle.subtitle = on
            ? `${this._profileLabel(profile)} · ${epLabel}`
            : `Off · ${epLabel}`;

        const headerSub = preset !== 'flat'
            ? `${epLabel} · EQ: ${preset}`
            : `${epLabel} · Profiles saved per output`;
        this._toggle.menu.setHeader('audio-volume-high-symbolic', 'Dolby Audio', headerSub);

        for (const [key, item] of this._profileItems.entries()) {
            item.setOrnament(
                key === profile
                    ? PopupMenu.Ornament.CHECK
                    : PopupMenu.Ornament.NONE
            );
        }
    }

    _onClicked() {
        if (this._busy)
            return;
        this._busy = true;
        this._run(['toggle'], () => {
            if (this._disposed)
                return;
            this._busy = false;
            this._readState();
        });
    }

    _selectProfile(key) {
        if (this._busy)
            return;
        this._busy = true;
        const args = this._on ? ['profile', key] : ['profile', key];
        this._run(args, () => {
            if (this._disposed)
                return;
            if (!this._on) {
                this._run(['on'], () => {
                    if (this._disposed)
                        return;
                    this._busy = false;
                    this._readState();
                });
                return;
            }
            this._busy = false;
            this._readState();
        });
    }

    _openSettings() {
        Main.panel.closeQuickSettings();
        try {
            const app = Shell.AppSystem.get_default().lookup_app(DOLBY_DESKTOP);
            if (app) {
                app.activate();
                return;
            }
            Gio.Subprocess.new([DOLBY_SETTINGS], Gio.SubprocessFlags.NONE);
        } catch (e) {
            log(`dolby: open settings ${e}`);
        }
    }

    _run(args, done) {
        try {
            const proc = Gio.Subprocess.new(
                [DOLBY, ...args],
                Gio.SubprocessFlags.STDOUT_PIPE | Gio.SubprocessFlags.STDERR_PIPE);
            proc.communicate_utf8_async(null, null, (source, result) => {
                try {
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
