// SPDX-License-Identifier: GPL-2.0-only
import Adw from 'gi://Adw';
import Gio from 'gi://Gio';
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
        page.add(footer);
    }
}
