// SPDX-License-Identifier: GPL-2.0-only
import Adw from 'gi://Adw';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Gtk from 'gi://Gtk';
import {ExtensionPreferences} from 'resource:///org/gnome/Shell/Extensions/js/extensions/prefs.js';
import {actions} from './gestures.js';

export default class TouchPreferences extends ExtensionPreferences {
    fillPreferencesWindow(window) {
        const settings = this.getSettings();
        const page = new Adw.PreferencesPage({title: 'Lapis Touch', icon_name: 'input-touchpad-symbolic'});
        window.add(page);
        const group = (title, description) => {
            const section = new Adw.PreferencesGroup({title, description});
            page.add(section);
            return section;
        };
        const bind = (row, key, prop) =>
            settings.bind(key, row, prop, Gio.SettingsBindFlags.DEFAULT);
        const choices = (section, key, title, labels) => {
            const row = new Adw.ComboRow({title, model: Gtk.StringList.new(labels)});
            section.add(row);
            bind(row, key, 'selected');
        };
        const bar = group('Tablet dock', 'Tap an app to launch or switch windows. Hold for window selection, pinning and reordering. Swipe the handle or tap it for tools.');
        choices(bar, 'placement', 'Reach', ['Left hand', 'Center', 'Right hand']);
        choices(bar, 'size', 'Touch targets', ['48 px', '56 px', '64 px']);
        for (const [key, title] of [
            ['pinned', 'Show GNOME favorites'],
            ['running', 'Show other running apps'],
            ['local-windows', 'Limit running indicators and tasks to this workspace'],
            ['tap-minimize', 'Tap a focused single window to minimize'],
            ['reserve', 'Keep maximized windows above the dock'],
            ['compact', 'Show only the handle'],
            ['hide-fullscreen', 'Hide in full-screen apps'],
            ['recent', 'Show recent apps in tablet tools'],
        ]) {
            const row = new Adw.SwitchRow({title});
            bar.add(row);
            bind(row, key, 'active');
        }
        const motion = group('Motion', 'Shorter Shell transitions reduce waiting time. GNOME’s reduced motion setting still takes priority.');
        choices(motion, 'speed', 'Animation duration', ['System default', 'Quick · 80%', 'Fast · 60%']);
        const distance = Adw.SpinRow.new_with_range(20, 100, 2);
        distance.title = 'Swipe distance in logical pixels';
        bind(distance, 'threshold', 'value');
        motion.add(distance);
        const gestures = group('Shortcuts', 'Hold for 450 ms and release. A long upward swipe travels at least 2½ times the swipe distance.');
        const ids = Object.keys(actions);
        for (const [key, title] of [
            ['leading', 'Left button'], ['trailing', 'Right button'],
            ['hold', 'Hold and release'], ['up', 'Swipe up'], ['far-up', 'Long swipe up'],
            ['left', 'Swipe left'], ['right', 'Swipe right'],
        ]) {
            const row = new Adw.ComboRow({
                title,
                model: Gtk.StringList.new(ids.map(id => actions[id][0])),
            });
            const sync = () => { row.selected = ids.indexOf(settings.get_string(key)); };
            sync();
            const id = settings.connect('changed::' + key, sync);
            window.connect('close-request', () => {
                settings.disconnect(id);
                return false;
            });
            row.connect('notify::selected', () => {
                if (ids[row.selected])
                    settings.set_string(key, ids[row.selected]);
            });
            gestures.add(row);
        }
        const reset = new Gtk.Button({label: 'Restore Lapis Touch defaults', css_classes: ['pill'], halign: Gtk.Align.CENTER});
        reset.connect('clicked', () => {
            for (const key of settings.settings_schema.list_keys())
                settings.reset(key);
        });
        const footer = new Adw.PreferencesGroup();
        footer.add(reset);
        addCompanions(window);
        page.add(footer);
    }
}

// Use the installed extensions' schemas, including per-user installs. Never
// copy settings or silently turn on clipboard access and other opt-in features.
function companionSettings(uuid, id) {
    const base = Gio.SettingsSchemaSource.get_default();
    for (const dir of [GLib.get_user_data_dir(), ...GLib.get_system_data_dirs()]) {
        const path = GLib.build_filenamev([dir, 'gnome-shell', 'extensions', uuid, 'schemas']);
        if (!GLib.file_test(path + '/gschemas.compiled', GLib.FileTest.EXISTS))
            continue;
        const schema = Gio.SettingsSchemaSource.new_from_directory(path, base, false).lookup(id, false);
        if (schema)
            return new Gio.Settings({settings_schema: schema});
    }
    const schema = base.lookup(id, true);
    return schema ? new Gio.Settings({settings_schema: schema}) : null;
}

function addCompanions(window) {
    const page = new Adw.PreferencesPage({title: 'Touch gestures', icon_name: 'input-touchscreen-symbolic'});
    window.add(page);
    const providers = [
        ['Touchshell', 'touchshell@touchshell.com', 'touchshell', [
            ['bottom-edge-swipe', 'Bottom edge swipe'],
            ['action-bar', 'Bottom action bar'],
            ['left-edge-swipe', 'Switch apps from the left edge'],
            ['top-center-swipe', 'Pull down calendar'],
            ['top-right-swipe', 'Pull down quick settings'],
            ['panel-auto-hide', 'Auto-hide top panel'],
            ['desktop-workspace-switch', 'Desktop workspace swipes'],
            ['desktop-vertical-swipe', 'Desktop vertical swipes'],
            ['overview-workspace-switch', 'Overview workspace swipes'],
            ['overview-vertical-swipe', 'Overview vertical swipes'],
            ['flick-to-close', 'Flick windows closed'],
            ['swipe-to-dismiss-notifications', 'Dismiss notifications'],
            ['auto-maximize-windows', 'Maximize new windows'],
            ['window-tiling-flick', 'Flick to tile'],
            ['text-action-fab', 'Floating text actions'],
        ]],
        ['TouchUp', 'touchup@mityax', 'touchup', [
            ['navigation-bar', 'TouchUp navigation bar'],
            ['desktop-background-gestures', 'Desktop gestures'],
            ['overview-background-gestures', 'Overview gestures'],
            ['window-preview-gestures', 'Drag and dismiss window previews'],
            ['panel-menus-swipe-to-open', 'Swipe panel menus open and closed'],
            ['notification-gestures', 'Notification gestures'],
            ['double-tap-to-sleep', 'Double tap to sleep'],
            ['screen-rotate-utils-floating-screen-rotate-button', 'Floating rotation button'],
            ['osk-key-popups', 'Keyboard popups'],
            ['osk-gestures-swipe-to-close', 'Swipe keyboard closed'],
            ['osk-gestures-extend-keys', 'Larger key hit areas'],
            ['osk-quick-paste-action', 'Keyboard paste button (reads clipboard)'],
            ['osk-space-bar-ime-switching', 'Swipe space to switch languages'],
            ['dash-to-dock-integration', 'Dash to Dock integration'],
        ]],
    ];
    for (const [name, uuid, suffix, features] of providers) {
        const settings = companionSettings(uuid, 'org.gnome.shell.extensions.' + suffix);
        const group = new Adw.PreferencesGroup({title: name, description: settings
            ? 'Uses ' + name + ' directly. Keep it enabled and assign each gesture to only one extension.'
            : 'Install ' + name + ' to manage its gestures here.'});
        page.add(group);
        if (!settings)
            continue;
        const advanced = new Adw.ActionRow({title: 'All ' + name + ' settings', activatable: true,
            subtitle: 'Fine-tune gestures, appearance and exceptions'});
        advanced.add_suffix(new Gtk.Image({icon_name: 'go-next-symbolic'}));
        advanced.connect('activated', () => {
            Gio.Subprocess.new(['gnome-extensions', 'prefs', uuid], Gio.SubprocessFlags.NONE);
        });
        group.add(advanced);
        for (const [prefix, title] of features) {
            const key = prefix + (suffix === 'touchup' ? '-enabled' : '-activation');
            if (!settings.settings_schema.has_key(key))
                continue;
            if (suffix === 'touchup') {
                const row = new Adw.SwitchRow({title});
                group.add(row);
                settings.bind(key, row, 'active', Gio.SettingsBindFlags.DEFAULT);
            } else {
                const values = ['off', 'auto', 'always'];
                const row = new Adw.ComboRow({title, model: Gtk.StringList.new(['Off', 'Tablet mode', 'Always'])});
                const sync = () => { row.selected = values.indexOf(settings.get_string(key)); };
                sync();
                const handler = settings.connect('changed::' + key, sync);
                window.connect('close-request', () => {
                    settings.disconnect(handler);
                    return false;
                });
                row.connect('notify::selected', () => {
                    if (values[row.selected])
                        settings.set_string(key, values[row.selected]);
                });
                group.add(row);
            }
        }
    }
}
