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
        const rows = {};
        const choices = (section, key, title, labels) => {
            const row = new Adw.ComboRow({title, model: Gtk.StringList.new(labels)});
            section.add(row);
            bind(row, key, 'selected');
            rows[key] = row;
        };
        const bar = group('Tablet dock', 'Tap an app to launch or switch windows. Hold for window selection, pinning and reordering. Swipe the handle or tap it for tools.');
        choices(bar, 'placement', 'Floating dock and tools position', ['Left hand', 'Center', 'Right hand']);
        choices(bar, 'size', 'Touch targets', ['48 px', '56 px', '64 px']);
        for (const [key, title] of [
            ['pinned', 'Show GNOME favorites'],
            ['running', 'Show other running apps'],
            ['local-windows', 'Limit running indicators and tasks to this workspace'],
            ['tap-minimize', 'Tap a focused single window to minimize'],
            ['compact', 'Show only the handle'],
            ['hide-fullscreen', 'Hide in full-screen apps'],
            ['recent', 'Show recent apps in tablet tools'],
        ]) {
            const row = new Adw.SwitchRow({title});
            bar.add(row);
            rows[key] = row;
            bind(row, key, 'active');
        }
        const appearance = group('Dock background', 'Blur softens detail behind the dock. A lower tint lets more of the background show through.');
        const blur = new Adw.SwitchRow({title: 'Blur background'});
        appearance.add(blur);
        const spin = (section, key, title, min, max, step) => {
            const row = Adw.SpinRow.new_with_range(min, max, step);
            row.title = title;
            bind(row, key, 'value');
            section.add(row);
            return row;
        };
        // Radius zero is the only off state, including for existing installations.
        const strength = Adw.SpinRow.new_with_range(1, 48, 1);
        strength.title = 'Blur radius (px)';
        appearance.add(strength);
        const tint = spin(appearance, 'tint-opacity', 'Theme tint (%)', 0, 85, 1);
        let lastRadius = 28;
        const syncBlur = () => {
            const radius = settings.get_int('blur-radius');
            lastRadius = radius || lastRadius;
            blur.active = radius > 0;
            strength.value = lastRadius;
            strength.visible = tint.visible = blur.active;
        };
        syncBlur();
        blur.connect('notify::active', () => {
            const radius = settings.get_int('blur-radius');
            if (blur.active !== (radius > 0))
                settings.set_int('blur-radius', blur.active ? lastRadius : 0);
        });
        strength.connect('notify::value', () => {
            if (blur.active)
                settings.set_int('blur-radius', Math.round(strength.value));
        });
        const blurHandler = settings.connect('changed::blur-radius', syncBlur);
        window.connect('close-request', () => {
            settings.disconnect(blurHandler);
            return false;
        });
        const visibility = group('Dock visibility', 'Auto-hide waits for inactivity. Intellihide hides the dock when a window reaches it. Windows stay above the dock or its reveal tab. Tap the tab to show the dock.');
        choices(visibility, 'hide-mode', 'Visibility', ['Always visible', 'Auto-hide', 'Intellihide']);
        const delay = spin(visibility, 'hide-delay', 'Hide delay (seconds)', 1, 15, 1);
        const motion = group('Motion', 'Shorter Shell transitions reduce waiting time. GNOME’s reduced motion setting still takes priority.');
        const animate = new Adw.SwitchRow({title: 'Animate gesture handle',
            subtitle: 'Follow swipes and signal when a gesture is ready.'});
        motion.add(animate);
        bind(animate, 'animate-handle', 'active');
        choices(motion, 'speed', 'Animation duration', ['System default', 'Quick · 80%', 'Fast · 60%']);
        const distance = Adw.SpinRow.new_with_range(20, 100, 2);
        distance.title = 'Swipe distance in logical pixels';
        bind(distance, 'threshold', 'value');
        motion.add(distance);
        const gestures = group('Shortcuts', 'Hold for 450 ms and release. A long upward swipe travels at least 2½ times the swipe distance.');
        for (const [key, title] of [
            ['leading', 'Left button'], ['trailing', 'Right button'],
            ['double-tap', 'Double tap handle'], ['hold', 'Hold and release'], ['up', 'Swipe up'], ['far-up', 'Long swipe up'],
            ['left', 'Swipe left'], ['right', 'Swipe right'],
        ]) {
            const ids = Object.keys(actions).filter(id => id !== 'overview' ||
                !['leading', 'trailing'].includes(key));
            const row = new Adw.ComboRow({
                title,
                model: Gtk.StringList.new(ids.map(id => actions[id][0])),
            });
            const sync = () => {
                const index = ids.indexOf(settings.get_string(key));
                row.selected = index < 0 ? ids.indexOf('none') : index;
            };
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
            rows[key] = row;
        }
        // Preserve the user's choices when switching modes, but only show
        // controls that can affect the current layout.
        const syncLayout = () => {
            const full = !settings.get_boolean('compact');
            const automatic = settings.get_int('hide-mode') !== 0;
            const apps = settings.get_boolean('pinned') || settings.get_boolean('running');
            for (const key of ['leading', 'trailing', 'pinned', 'running', 'hide-mode'])
                rows[key].visible = full;
            rows['local-windows'].visible = rows['tap-minimize'].visible = full && apps;
            delay.visible = full && automatic;
        };
        syncLayout();
        const layoutHandler = settings.connect('changed', syncLayout);
        window.connect('close-request', () => {
            settings.disconnect(layoutHandler);
            return false;
        });
        const reset = new Gtk.Button({label: 'Restore Lapis Touch defaults', css_classes: ['pill'], halign: Gtk.Align.CENTER});
        reset.connect('clicked', () => {
            for (const key of settings.settings_schema.list_keys())
                settings.reset(key);
        });
        const footer = new Adw.PreferencesGroup();
        footer.add(reset);
        addOptions(window, settings);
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
    const providers = [
        ['Screen edges and windows', 'touchshell@touchshell.com', 'touchshell', [
            ['left-edge-swipe', 'Switch apps from the left edge'],
            ['panel-auto-hide', 'Auto-hide top panel'],
            ['desktop-workspace-switch', 'Desktop workspace swipes'],
            ['desktop-vertical-swipe', 'Desktop vertical swipes'],
            ['overview-workspace-switch', 'Overview workspace swipes'],
            ['overview-vertical-swipe', 'Overview vertical swipes'],
            ['auto-maximize-windows', 'Maximize new windows'],
            ['window-tiling-flick', 'Flick to tile'],
            ['text-action-fab', 'Floating text actions'],
        ]],
        ['Navigation and typing', 'touchup@mityax', 'touchup', [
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
        ]],
    ];
    for (const [name, uuid, suffix, features] of providers) {
        const settings = companionSettings(uuid, 'org.gnome.shell.extensions.' + suffix);
        if (!settings)
            continue;
        const group = new Adw.PreferencesGroup({title: name});
        const overlap = suffix === 'touchup' ? 'navigation-bar-enabled' : 'bottom-edge-swipe-activation';
        const shell = new Gio.Settings({schema_id: 'org.gnome.shell'});
        if (settings.settings_schema.has_key(overlap) && shell.get_strv('enabled-extensions').includes(uuid)) {
            const row = new Adw.ActionRow({title: 'Bottom edge conflict',
                subtitle: 'Another control uses the same area as the dock.'});
            const fix = new Gtk.Button({label: 'Keep dock only', valign: Gtk.Align.CENTER});
            const sync = () => {
                row.visible = suffix === 'touchup' ? settings.get_boolean(overlap) : settings.get_string(overlap) !== 'off';
            };
            fix.connect('clicked', () => {
                if (suffix === 'touchup')
                    settings.set_boolean(overlap, false);
                else
                    settings.set_string(overlap, 'off');
            });
            const id = settings.connect('changed::' + overlap, sync);
            window.connect('close-request', () => { settings.disconnect(id); return false; });
            sync();
            row.add_suffix(fix);
            group.add(row);
        }
        if (!page.get_parent())
            window.add(page);
        page.add(group);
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

function addOptions(window, settings) {
    const page = new Adw.PreferencesPage({title: 'Customize', icon_name: 'preferences-desktop-appearance-symbolic'});
    window.add(page);
    const group = title => {
        const g = new Adw.PreferencesGroup({title});
        page.add(g);
        return g;
    };
    const bind = (g, row, key, prop) => {
        g.add(row);
        settings.bind(key, row, prop, Gio.SettingsBindFlags.DEFAULT);
    };
    const toggle = (g, key, title, subtitle = '') =>
        bind(g, new Adw.SwitchRow({title, subtitle}), key, 'active');
    const number = (g, key, title, step = 1) => {
        const [, range] = settings.settings_schema.get_key(key).get_range().recursiveUnpack();
        const row = Adw.SpinRow.new_with_range(range[0], range[1], step);
        row.title = title;
        bind(g, row, key, 'value');
    };
    const combo = (g, key, title, labels) =>
        bind(g, new Adw.ComboRow({title, model: Gtk.StringList.new(labels)}), key, 'selected');

    const design = group('Dock preview');
    const preview = new Gtk.DrawingArea({content_height: 106});
    design.add(preview);
    preview.set_draw_func((_widget, cr, width, height) => {
        const val = key => settings.get_int(key);
        const compact = settings.get_boolean('compact');
        const w = compact ? 100 : width * [1, 0.85, 0.66][val('layout')];
        const h = ([48, 56, 64][val('size')] + 2 * val('padding')) * 0.8;
        const x = (width - w) / 2;
        const y = (height - h) / 2;
        const rounded = (a, b, c, d, r) => {
            r = Math.min(c / 2, d / 2, r);
            for (const [i, [cx, cy]] of [[c-r, r], [c-r, d-r], [r, d-r], [r,r]].entries())
                cr.arc(a+cx, b+cy, r, (i-1)*Math.PI/2, i*Math.PI/2);
            cr.closePath();
            cr.fill();
        };
        cr.setSourceRGBA(0.35,0.38,0.42,val('blur-radius') ? 0.22+val('tint-opacity')/140 : 1);
        rounded(x,y,w,h,val('corners'));
        const size = Math.min(h-10, val('icon-size') * 0.8);
        if (!compact) {
            for (let i=0, a=x+12; a+size<x+w-84; a+=size+val('gap')+6, i++) {
                cr.setSourceRGBA(0.25 + (i%3)*0.25,0.5,0.92-(i%3)*0.24,0.95);
                rounded(a,(height-size)/2,size,size,size/4);
            }
        }
        const accent = Adw.StyleManager.get_default().accent_color_rgba;
        const color = [[accent.red,accent.green,accent.blue],[1,1,1],[0.05,0.05,0.05],[0.2,0.5,1],[1,0.4,0.45]][val('handle-color')];
        cr.setSourceRGB(...color);
        const line = val('handle-width')*0.8;
        rounded(x+w-45-line/2,(height-val('handle-height'))/2,line,val('handle-height'),6);
    });
    const changed = settings.connect('changed', () => preview.queue_draw());
    window.connect('close-request', () => { settings.disconnect(changed); return false; });
    const layouts = ['Full width', 'Floating', 'Compact dock'];
    combo(design, 'layout', 'Layout', layouts);
    combo(design, 'portrait-layout', 'Portrait layout', ['Same as landscape', ...layouts]);
    combo(design, 'portrait-size', 'Portrait touch targets', ['Same as landscape', '48 px', '56 px', '64 px']);
    for (const [key, title] of [['icon-size','Icon size'],['gap','Icon spacing'],['padding','Vertical padding'],
        ['corners','Corner radius'],['handle-width','Handle width'],['handle-height','Handle thickness']])
        number(design, key, title + ' (px)');
    combo(design, 'handle-color', 'Handle color', ['System accent','White','Black','Blue','Coral']);
    number(design,'saturation','Tint saturation (%)',5);
    const apps = group('Apps and gestures');
    for (const [key,title] of [
        ['labels','App labels'],['badges','Unread notification counts'],['workspace-dots','Workspace buttons'],
        ['separator','Separate pinned and running apps'],['magnify','Enlarge icons as you slide'],
        ['previews','Window previews on hold'],['drag-icons','Drag pins to reorder or drag a window to a screen edge to tile'],
        ['interactive','Follow upward swipes into Overview'],['hints','Preview handle actions'],
        ['quick-levels','Swipe vertically on the left button for brightness or right for volume'],
        ['auto-animate','Animate app launches and dock transitions'],['battery-indicator','Battery and charging status'],
        ['wallpaper-color','Tint from wallpaper'],['adaptive-blur','Reduce blur on low battery or high GPU frequency'],
        ['stylus-guard','Ignore dock touches while the pen is in use']])
        toggle(apps,key,title);
    const modes = group('Profiles');
    toggle(modes,'game-mode','Game mode','Protect against accidental touches. Use Overview to reach the dock.');
    toggle(modes,'reading-mode','Reading mode','Hide the dock after inactivity and temporarily adjust brightness.');
    number(modes,'reading-brightness','Reading brightness (%)');
    for (const [key,title] of [['hidden-apps','Hide dock'],['protected-apps','Disable gestures'],['reading-apps','Use reading mode']]) {
        const row = new Adw.EntryRow({title: title + ' · desktop IDs, comma separated', show_apply_button: true});
        const sync = () => { row.text = settings.get_strv(key).join(', '); };
        sync();
        row.connect('apply', () => settings.set_strv(key, row.text.split(',').map(s => s.trim()).filter(Boolean)));
        const id = settings.connect('changed::' + key, sync);
        window.connect('close-request', () => {settings.disconnect(id); return false;});
        modes.add(row);
    }
    const tools = group('Tablet tools');
    toggle(tools,'split-keyboard','Split floating keyboard');
    number(tools,'keyboard-width','Floating keyboard width (%)');
    number(tools,'keyboard-size','Key height (px)');
    toggle(tools,'clipboard-history','Remember copied text','Opt in to store up to 10 text entries in memory. Copies may include passwords. Locking clears the list.');
    number(tools,'clip-time','Clear history after inactivity (minutes)');
}
