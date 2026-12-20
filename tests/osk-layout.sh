#!/usr/bin/env bash
# Exercise the PC layout and numeric fallback on a private Wayland display.
set -euo pipefail
cd "$(dirname "$0")/.."
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
export HOME="$root" XDG_RUNTIME_DIR="$root/run" XDG_DATA_HOME="$root/data"
export XDG_CONFIG_HOME="$root/config" XDG_CACHE_HOME="$root/cache"
export GSETTINGS_BACKEND=keyfile LIBGL_ALWAYS_SOFTWARE=1 GTK_A11Y=none
unset DISPLAY WAYLAND_DISPLAY DBUS_SESSION_BUS_ADDRESS SESSION_MANAGER XAUTHORITY GNOME_SHELL_SESSION_MODE
ext="$XDG_DATA_HOME/gnome-shell/extensions/osk@lapis"
mkdir -p "$ext" "$XDG_RUNTIME_DIR"
cp -r sm8650/lapis-utils/lapis-osk/. "$ext/"
glib-compile-schemas --strict "$ext/schemas"
mv "$ext/extension.js" "$ext/subject.js"
cat >"$ext/extension.js" <<'JS'
import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import LapisOSK from './subject.js';

export default class Test extends LapisOSK {
    enable() {
        super.enable();
        GLib.timeout_add(GLib.PRIORITY_DEFAULT, 1500, () => {
            try {
                const kb = Main.keyboard._keyboard;
                const purpose = Clutter.InputContentPurpose;
                const load = Gio.File.prototype.load_contents;
                for (const type of [purpose.NORMAL, purpose.DIGITS, purpose.NORMAL]) {
                    kb._updateLayout('us', type);
                    if (Boolean(kb._layers.caps) !== (type === purpose.NORMAL))
                        throw new Error('Unexpected layers ' + Object.keys(kb._layers));
                    if (Gio.File.prototype.load_contents !== load)
                        throw new Error('File loader changed');
                    kb._setActiveLevel('default');
                    if (type === purpose.NORMAL) {
                        const keys = kb._layers.default.get_children().map(k => k.keyButton);
                        for (const [level, letter, hint] of [
                            ['default', 'q', '1'], ['shift', 'Q', '1'],
                            ['caps', 'A', '@'], ['capsshift', 'm', '?'],
                        ]) {
                            const key = kb._layers[level].get_children().find(
                                k => k.keyButton.accessible_name === letter);
                            const legends = key?.keyButton.get_child().get_children();
                            if (legends?.[0].text !== letter || legends[1].text !== hint ||
                                key._extendedKeys[0] !== hint)
                                throw new Error('Wrong secondary key for ' + letter);
                        }
                        const number = keys.find(k => k.accessible_name === '1');
                        const labels = number?.get_child().get_children().map(l => l.text);
                        if (labels?.join('') !== '1!')
                            throw new Error('Missing number or shifted symbol');
                        if (!keys.some(k => k.has_style_class_name('lapis-nav-key')))
                            throw new Error('Missing navigation key styling');
                        if (!keys.some(k => k.get_child()?.style_class === 'lapis-space-mark'))
                            throw new Error('Missing space key marker');
                    }
                }
                // Chromium reports an empty buffer while the IM is composing
                // its first word. Repeating that report must not relatch Shift.
                const im = Main.inputMethod;
                const hints = kb._contentHints;
                const preedit = im.hasPreedit;
                const surrounding = im.getSurroundingText;
                const request = im.request_surrounding;
                try {
                    let composing = false;
                    im.hasPreedit = () => composing;
                    im.getSurroundingText = () => ['', 0, 0];
                    im.request_surrounding = () => im.emit('surrounding-text-set');
                    kb._contentHints = Clutter.InputContentHintFlags.AUTO_CAPITALIZATION;
                    kb._updateLevelFromHints(false);
                    if (kb._currentPage !== kb._layers.shift)
                        throw new Error('Missing initial capital');
                    composing = true;
                    kb._updateLevelFromHints(true);
                    im.emit('surrounding-text-set');
                    if (kb._currentPage !== kb._layers.default)
                        throw new Error('Auto Shift repeated during composition');
                    kb._setActiveLevel('shift');
                    kb._setLatched(true);
                    kb._updateLevelFromHints(true);
                    if (kb._currentPage !== kb._layers.shift)
                        throw new Error('Explicit Shift lock lost');
                    kb._setLatched(false);
                    kb._lapisCaps = true;
                    kb._setActiveLevel('default');
                    kb._updateLevelFromHints(true);
                    if (kb._currentPage !== kb._layers.caps)
                        throw new Error('Caps Lock lost');
                } finally {
                    im.hasPreedit = preedit;
                    im.getSurroundingText = surrounding;
                    im.request_surrounding = request;
                    kb._contentHints = hints;
                    kb._lapisCaps = false;
                    kb._setActiveLevel('default');
                }
                const strip = kb._suggestions;
                const toolbar = kb.get_children().find(c => c.style_class === 'lapis-toolbar');
                if (!toolbar?.contains(strip))
                    throw new Error('Suggestions outside the toolbar');
                let selected = false;
                kb.addSuggestion('example', () => { selected = true; });
                const candidate = strip.get_last_child();
                kb.setSuggestionsVisible(false);
                if (candidate.visible)
                    throw new Error('Hidden suggestion still visible');
                kb.setSuggestionsVisible(true);
                this._settings.set_boolean('enable-toolbar', false);
                if (strip.get_parent() !== kb)
                    throw new Error('Disabling toolbar lost the suggestion strip');
                this._settings.set_boolean('enable-toolbar', true);
                if (!toolbar.contains(strip) || !candidate.visible)
                    throw new Error('Re-enabling toolbar lost suggestions');
                candidate.emit('clicked', 1);
                if (!selected)
                    throw new Error('Suggestion callback lost');
                kb.resetSuggestions();
                if (!this._settings.get_boolean('click-sound') ||
                    !this._settings.get_boolean('click-sound-key-tones') ||
                    this._settings.get_string('click-sound-style') !== 'soft' ||
                    this._settings.get_int('click-sound-volume') !== 60)
                    throw new Error('Unexpected click sound defaults');
                if (this._settings.settings_schema.has_key('vibration'))
                    throw new Error('Vibration setting should be removed');
                if (!this.dir.get_child('click.wav').query_exists(null) ||
                    !this.dir.get_child('lib').get_child('sound.js').query_exists(null) ||
                    this.dir.get_child('lib').get_child('haptic.py').query_exists(null))
                    throw new Error('Unexpected feedback assets');
                for (const style of ['click', 'tick', 'pop', 'mechanical', 'soft'])
                    this._settings.set_string('click-sound-style', style);
                this._settings.set_int('click-sound-volume', 0);
                this._settings.set_int('click-sound-volume', 85);
                this._settings.set_boolean('click-sound-key-tones', false);
                this._settings.set_boolean('click-sound-key-tones', true);
                this._settings.set_boolean('click-sound', false);
                this._settings.set_boolean('click-sound', true);
                const cached = GLib.build_filenamev([GLib.get_user_cache_dir(), 'lapis-osk', 'v2-soft-85-default.wav']);
                if (!GLib.file_test(cached, GLib.FileTest.EXISTS))
                    throw new Error('Generated click sound missing: ' + cached);
                console.log('LIFECYCLE completed');
            } catch (e) {
                console.error('LIFECYCLE failed ' + e + ' ' + e.stack);
            }
            return GLib.SOURCE_REMOVE;
        });
    }
}
JS
dbus-run-session -- bash -se <<'SESSION'
gsettings set org.gnome.desktop.a11y.applications screen-keyboard-enabled true
gsettings set org.gnome.shell disabled-extensions "[]"
gsettings set org.gnome.shell enabled-extensions "['osk@lapis']"
gsettings set org.gnome.shell disable-user-extensions false
gsettings set org.gnome.shell welcome-dialog-last-shown-version '99'
gnome-shell --wayland --headless --virtual-monitor 1280x800 --no-x11 >"$HOME/shell.log" 2>&1 &
pid=$!
for i in {1..60}; do
    grep -q 'LIFECYCLE' "$HOME/shell.log" && break
    kill -0 "$pid" || break
    sleep 1
done
# Leave the extension enabled to exercise Shell's actual destruction order.
kill -TERM "$pid" 2>/dev/null || true
wait "$pid" || true
SESSION
log="$root/shell.log"
if ! grep -q 'LIFECYCLE completed' "$log" ||
   ! grep -q 'Shutting down GNOME Shell' "$log" ||
   grep -Eq 'LIFECYCLE failed|JS ERROR|CRITICAL|already disposed|Spurious clutter_actor_allocate' "$log"; then
    tail -80 "$log" >&2
    exit 1
fi
echo 'Lapis OSK layout checks passed'
