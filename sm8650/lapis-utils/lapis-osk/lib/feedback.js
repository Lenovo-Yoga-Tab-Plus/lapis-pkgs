import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {KEY_TONES, pruneOldSoundFiles, writeSoundPack} from './sound.js';

const SAMPLE_PREFIX = 'lapis-osk-';

function classifyKey(actor) {
    if (actor.has_style_class_name?.('lapis-enter-key'))
        return 'enter';
    const name = actor.accessible_name;
    if (name === 'Space')
        return 'space';
    if (name === 'Enter' || name === 'Return')
        return 'enter';
    if (name === 'Backspace' || name === 'Delete')
        return 'backspace';
    const child = actor.get_child?.();
    if (child?.has_style_class_name?.('lapis-space-mark'))
        return 'space';
    if (child?.icon_name === 'osk-delete-symbolic')
        return 'backspace';
    return 'default';
}

export function installFeedback(extension, settings) {
    const sounds = new Gio.Settings({schema_id: 'org.gnome.desktop.sound'});
    const fallback = extension.dir.get_child('click.wav');
    let pack = {default: fallback, space: fallback, backspace: fallback, enter: fallback};
    let destroyed = false;
    let uploadReady = false;
    let uploading = false;
    let uploadQueued = false;
    let debounceId = 0;

    function uploadPack() {
        if (destroyed)
            return;
        if (uploading) {
            uploadQueued = true;
            return;
        }
        const volume = settings.get_int('click-sound-volume');
        if (volume <= 0)
            return;
        uploading = true;
        uploadQueued = false;
        let index = 0;
        let allOk = true;

        const uploadNext = () => {
            if (destroyed || index >= KEY_TONES.length) {
                uploading = false;
                if (!destroyed && index >= KEY_TONES.length)
                    uploadReady = allOk;
                if (!destroyed && uploadQueued)
                    uploadPack();
                return;
            }
            const tone = KEY_TONES[index++];
            const path = pack[tone]?.get_path();
            if (!path) {
                allOk = false;
                uploadNext();
                return;
            }
            try {
                const proc = Gio.Subprocess.new(
                    ['/usr/bin/pactl', 'upload-sample', path, `${SAMPLE_PREFIX}${tone}`],
                    Gio.SubprocessFlags.STDERR_SILENCE);
                proc.wait_check_async(null, (p, res) => {
                    try {
                        if (!p.wait_check_finish(res))
                            allOk = false;
                    } catch {
                        allOk = false;
                    }
                    uploadNext();
                });
            } catch {
                uploading = false;
                uploadReady = false;
            }
        };

        uploadNext();
    }

    function unloadPack() {
        uploadReady = false;
        uploadQueued = false;
        for (const tone of KEY_TONES) {
            try {
                Gio.Subprocess.new(
                    ['/usr/bin/pactl', 'remove-sample', `${SAMPLE_PREFIX}${tone}`],
                    Gio.SubprocessFlags.STDERR_SILENCE);
            } catch {
                // Best-effort cache cleanup.
            }
        }
    }

    function rebuildPack(immediate = false) {
        if (debounceId) {
            GLib.source_remove(debounceId);
            debounceId = 0;
        }
        const style = settings.get_string('click-sound-style');
        const volume = settings.get_int('click-sound-volume');
        if (volume <= 0) {
            unloadPack();
            return;
        }
        try {
            pack = writeSoundPack(style, volume);
            pruneOldSoundFiles(style, volume);
        } catch (e) {
            console.warn('Lapis OSK: failed to generate click sound', e);
            pack = {default: fallback, space: fallback, backspace: fallback, enter: fallback};
            uploadReady = false;
            return;
        }
        if (immediate) {
            uploadPack();
        } else {
            debounceId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 120, () => {
                debounceId = 0;
                uploadPack();
                return GLib.SOURCE_REMOVE;
            });
        }
    }

    function playTone(tone) {
        if (uploadReady) {
            try {
                // Route clicks through PipeWire's cached sample player so they
                // get PW_KEY_NODE_ASYNC and downstream graph drain waiting,
                // avoiding first-block underruns and end-of-click crackle.
                const proc = Gio.Subprocess.new(
                    ['/usr/bin/pactl', 'play-sample', `${SAMPLE_PREFIX}${tone}`],
                    Gio.SubprocessFlags.STDERR_SILENCE);
                proc.wait_check_async(null, (p, res) => {
                    try {
                        if (!p.wait_check_finish(res) && !destroyed) {
                            uploadReady = false;
                            uploadPack();
                        }
                    } catch {
                        if (!destroyed) {
                            uploadReady = false;
                            uploadPack();
                        }
                    }
                });
                return;
            } catch {
                uploadReady = false;
            }
        }
        const file = pack[tone] ?? pack.default ?? fallback;
        global.display.get_sound_player().play_from_file(file, 'Keyboard click', null);
    }

    const styleId = settings.connect('changed::click-sound-style', () => rebuildPack(false));
    const volumeId = settings.connect('changed::click-sound-volume', () => rebuildPack(false));
    rebuildPack(true);

    // One sound per physical press, including numeric and emoji keys.
    const eventId = global.stage.connect('captured-event', (_, event) => {
        const type = event.type();
        if (type !== Clutter.EventType.TOUCH_BEGIN &&
            !(type === Clutter.EventType.BUTTON_PRESS && event.get_button() === 1 &&
              !event.is_pointer_emulated?.()))
            return Clutter.EVENT_PROPAGATE;
        if (!settings.get_boolean('click-sound') ||
            !sounds.get_boolean('event-sounds') ||
            settings.get_int('click-sound-volume') <= 0)
            return Clutter.EVENT_PROPAGATE;
        const keyboard = Main.keyboard._keyboard;
        if (!keyboard || !Main.keyboard.visible || Main.sessionMode.isLocked)
            return Clutter.EVENT_PROPAGATE;
        let actor = global.stage.get_event_actor(event);
        if (!actor || !keyboard.contains(actor))
            return Clutter.EVENT_PROPAGATE;
        while (actor && actor !== keyboard && !actor.has_style_class_name?.('keyboard-key'))
            actor = actor.get_parent();
        if (actor && actor !== keyboard) {
            const tone = settings.get_boolean('click-sound-key-tones')
                ? classifyKey(actor)
                : 'default';
            playTone(tone);
        }
        return Clutter.EVENT_PROPAGATE;
    });

    return {
        destroy() {
            destroyed = true;
            if (debounceId) {
                GLib.source_remove(debounceId);
                debounceId = 0;
            }
            global.stage.disconnect(eventId);
            settings.disconnect(styleId);
            settings.disconnect(volumeId);
        },
    };
}
