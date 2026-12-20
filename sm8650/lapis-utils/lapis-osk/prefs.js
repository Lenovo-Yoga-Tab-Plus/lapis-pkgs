import Adw from 'gi://Adw';
import Gio from 'gi://Gio';
import Gtk from 'gi://Gtk';
import {ExtensionPreferences, gettext as _} from 'resource:///org/gnome/Shell/Extensions/js/extensions/prefs.js';
import {SOUND_LABELS, SOUND_STYLES, pruneOldSoundFiles, writeSoundPack} from './lib/sound.js';

export default class LapisOskPreferences extends ExtensionPreferences {
    fillPreferencesWindow(window) {
        const settings = this.getSettings();
        const signalIds = [];
        window.default_width = 560;
        window.default_height = 600;

        let previewBusy = false;
        let previewQueued = false;
        let previewUsed = false;
        let closed = false;

        window.connect('close-request', () => {
            closed = true;
            for (const id of signalIds)
                settings.disconnect(id);
            signalIds.length = 0;
            previewQueued = false;
            if (previewUsed) {
                try {
                    Gio.Subprocess.new(
                        ['/usr/bin/pactl', 'remove-sample', 'lapis-osk-preview'],
                        Gio.SubprocessFlags.STDERR_SILENCE);
                } catch {
                    // Best-effort cleanup.
                }
            }
            return false;
        });

        const page = new Adw.PreferencesPage({
            title: _('Lapis OSK'),
            icon_name: 'input-keyboard-symbolic',
        });
        window.add(page);

        const layout = new Adw.PreferencesGroup({title: _('Keyboard')});
        page.add(layout);

        layout.add(this._switch(settings, 'enable-toolbar',
            _('Toolbar'),
            _('Paste, emoji, language badge, one-handed, settings, hide')));

        const feedback = new Adw.PreferencesGroup({title: _('Key sound')});
        page.add(feedback);

        feedback.add(this._switch(settings, 'click-sound',
            _('Click sound'), _('Follows the system sound effects setting')));

        const styleRow = this._combo(
            settings,
            signalIds,
            'click-sound-style',
            _('Sound style'),
            _('Choose the character of the key press sound'),
            SOUND_STYLES,
            SOUND_LABELS.map(label => _(label)));
        feedback.add(styleRow);

        const levelRow = new Adw.ActionRow({
            title: _('Sound level'),
            subtitle: _('Volume relative to system sound effects'),
        });
        const levelScale = new Gtk.Scale({
            orientation: Gtk.Orientation.HORIZONTAL,
            adjustment: new Gtk.Adjustment({
                lower: 0,
                upper: 100,
                step_increment: 5,
                page_increment: 10,
                value: settings.get_int('click-sound-volume'),
            }),
            hexpand: true,
            width_request: 180,
            valign: Gtk.Align.CENTER,
            draw_value: false,
            round_digits: 0,
        });
        const levelLabel = new Gtk.Label({
            label: `${settings.get_int('click-sound-volume')}%`,
            width_chars: 4,
            xalign: 1,
            valign: Gtk.Align.CENTER,
        });
        levelScale.connect('value-changed', () => {
            const val = Math.round(levelScale.get_value());
            levelLabel.label = `${val}%`;
            if (settings.get_int('click-sound-volume') !== val)
                settings.set_int('click-sound-volume', val);
        });
        signalIds.push(settings.connect('changed::click-sound-volume', () => {
            const val = settings.get_int('click-sound-volume');
            if (Math.round(levelScale.get_value()) !== val)
                levelScale.set_value(val);
            levelLabel.label = `${val}%`;
        }));
        levelRow.add_suffix(levelScale);
        levelRow.add_suffix(levelLabel);
        feedback.add(levelRow);

        const tonesRow = this._switch(settings, 'click-sound-key-tones',
            _('Special key tones'),
            _('Slightly different tone for Space, Backspace, and Enter'));
        feedback.add(tonesRow);

        const previewRow = new Adw.ActionRow({
            title: _('Preview sound'),
            subtitle: _('Play the selected style at the current level'),
        });
        const previewBtn = new Gtk.Button({
            label: _('Test'),
            valign: Gtk.Align.CENTER,
        });
        const runPreview = () => {
            if (previewBusy) {
                previewQueued = true;
                return;
            }
            const vol = settings.get_int('click-sound-volume');
            if (vol <= 0)
                return;
            const style = settings.get_string('click-sound-style');
            previewBusy = true;
            previewQueued = false;
            const finishPreview = () => {
                previewBusy = false;
                if (!closed && previewQueued)
                    runPreview();
            };
            try {
                const pack = writeSoundPack(style, vol);
                pruneOldSoundFiles(style, vol);
                const path = pack.default?.get_path();
                if (!path) {
                    finishPreview();
                    return;
                }
                previewUsed = true;
                const upload = Gio.Subprocess.new(
                    ['/usr/bin/pactl', 'upload-sample', path, 'lapis-osk-preview'],
                    Gio.SubprocessFlags.STDERR_SILENCE);
                upload.wait_check_async(null, (proc, res) => {
                    try {
                        if (!closed && proc.wait_check_finish(res)) {
                            const play = Gio.Subprocess.new(
                                ['/usr/bin/pactl', 'play-sample', 'lapis-osk-preview'],
                                Gio.SubprocessFlags.STDERR_SILENCE);
                            play.wait_async(null, (pp, pr) => {
                                try {
                                    pp.wait_finish(pr);
                                } catch {
                                    // Ignore preview exit errors.
                                }
                                finishPreview();
                            });
                            return;
                        }
                    } catch (e) {
                        console.warn('Lapis OSK: preview sound failed', e);
                    }
                    finishPreview();
                });
            } catch (e) {
                console.warn('Lapis OSK: preview sound failed', e);
                finishPreview();
            }
        };
        previewBtn.connect('clicked', runPreview);
        previewRow.add_suffix(previewBtn);
        previewRow.activatable_widget = previewBtn;
        feedback.add(previewRow);

        const syncSoundSensitivity = () => {
            const active = settings.get_boolean('click-sound');
            styleRow.sensitive = active;
            levelRow.sensitive = active;
            tonesRow.sensitive = active;
            previewRow.sensitive = active && settings.get_int('click-sound-volume') > 0;
        };
        syncSoundSensitivity();
        signalIds.push(
            settings.connect('changed::click-sound', syncSoundSensitivity),
            settings.connect('changed::click-sound-volume', syncSoundSensitivity));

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
            const active = settings.get_boolean('compact-height');
            portraitRow.sensitive = active;
            landscapeRow.sensitive = active;
        };
        syncSizeSensitivity();
        signalIds.push(
            settings.connect('changed::compact-height', syncSizeSensitivity));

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
