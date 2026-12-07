import Adw from 'gi://Adw';
import Gio from 'gi://Gio';
import Gtk from 'gi://Gtk';
import {ExtensionPreferences, gettext as _} from 'resource:///org/gnome/Shell/Extensions/js/extensions/prefs.js';

export default class LapisOskPreferences extends ExtensionPreferences {
    fillPreferencesWindow(window) {
        const settings = this.getSettings();
        const signalIds = [];
        window.default_width = 560;
        window.default_height = 600;

        window.connect('close-request', () => {
            for (const id of signalIds)
                settings.disconnect(id);
            signalIds.length = 0;
            return false;
        });

        const page = new Adw.PreferencesPage({
            title: _('Lapis OSK'),
            icon_name: 'input-keyboard-symbolic',
        });
        window.add(page);

        const layout = new Adw.PreferencesGroup({
            title: _('Layout'),
            description: _('Full desktop keyboard or compact tablet layout'),
        });
        page.add(layout);

        const styleRow = this._combo(
            settings,
            signalIds,
            'layout-style',
            _('Layout style'),
            _('Full: numbers, shifted punctuation, arrows, Ctrl, Alt, Caps'),
            ['full', 'samsung', 'number-row', 'stock'],
            [_('Full keyboard'), _('Compact (Samsung / Gboard)'), _('Number row'), _('Stock')]);
        layout.add(styleRow);

        layout.add(this._switch(settings, 'enable-toolbar',
            _('Toolbar'),
            _('Paste, emoji, language badge, cursor arrows, layout toggle, one-handed, settings, hide')));

        const size = new Adw.PreferencesGroup({title: _('Size')});
        page.add(size);

        size.add(this._switch(settings, 'compact-height',
            _('Custom height'),
            _('Use the configured portrait and landscape screen-height fractions')));

        const portraitRow = this._spin(settings, 'height-portrait',
            _('Portrait height'),
            _('Fraction of screen height (0.18 – 0.55)'),
            0.18, 0.55, 0.01);
        size.add(portraitRow);

        const landscapeRow = this._spin(settings, 'height-landscape',
            _('Landscape height'),
            _('Fraction of screen height (0.18 – 0.55)'),
            0.18, 0.55, 0.01);
        size.add(landscapeRow);

        const syncSizeSensitivity = () => {
            const active = settings.get_boolean('compact-height') ||
                settings.get_string('layout-style') === 'full';
            portraitRow.sensitive = active;
            landscapeRow.sensitive = active;
        };
        syncSizeSensitivity();
        signalIds.push(
            settings.connect('changed::compact-height', syncSizeSensitivity),
            settings.connect('changed::layout-style', syncSizeSensitivity));

        const handed = new Adw.PreferencesGroup({title: _('One-handed mode')});
        page.add(handed);

        handed.add(this._combo(
            settings,
            signalIds,
            'one-handed-mode',
            _('Dock side'),
            _('Also available from the toolbar button'),
            ['off', 'left', 'right'],
            [_('Off'), _('Left'), _('Right')]));

        const look = new Adw.PreferencesGroup({title: _('Appearance')});
        page.add(look);

        look.add(this._combo(
            settings,
            signalIds,
            'theme-style',
            _('Theme'),
            _('Auto switches with GNOME light/dark mode'),
            ['auto', 'lapis-dark', 'lapis-light', 'stock'],
            [_('Auto (Follow System)'), _('Lapis Dark'), _('Lapis Light'), _('Stock (layout only)')]));

        const behaviour = new Adw.PreferencesGroup({
            title: _('Behaviour'),
            description: _('Leave this off if Touchshell or TouchUp already manage when the keyboard appears'),
        });
        page.add(behaviour);

        behaviour.add(this._switch(settings, 'force-enable-a11y-osk',
            _('Force accessibility OSK on'),
            _('Sets screen-keyboard-enabled while this extension is active')));
    }

    _combo(settings, signalIds, key, title, subtitle, values, labels) {
        const row = new Adw.ComboRow({title, subtitle});
        row.model = new Gtk.StringList({strings: labels});
        row.selected = Math.max(0, values.indexOf(settings.get_string(key)));
        row.connect('notify::selected', () => {
            settings.set_string(key, values[row.selected] ?? values[0]);
        });
        signalIds.push(settings.connect(`changed::${key}`, () => {
            const idx = values.indexOf(settings.get_string(key));
            if (idx >= 0 && row.selected !== idx)
                row.selected = idx;
        }));
        return row;
    }

    _switch(settings, key, title, subtitle) {
        const row = new Adw.SwitchRow({title, subtitle});
        settings.bind(key, row, 'active', Gio.SettingsBindFlags.DEFAULT);
        return row;
    }

    _spin(settings, key, title, subtitle, min, max, step) {
        const row = new Adw.SpinRow({
            title,
            subtitle,
            adjustment: new Gtk.Adjustment({
                lower: min,
                upper: max,
                step_increment: step,
                page_increment: step * 5,
            }),
            digits: 2,
        });
        settings.bind(key, row, 'value', Gio.SettingsBindFlags.DEFAULT);
        return row;
    }
}
