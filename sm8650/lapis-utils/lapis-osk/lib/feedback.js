import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {pruneOldSoundFiles, writeSoundPack} from './sound.js';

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

    function rebuildPack() {
        const style = settings.get_string('click-sound-style');
        const volume = settings.get_int('click-sound-volume');
        if (volume <= 0)
            return;
        try {
            pack = writeSoundPack(style, volume);
            pruneOldSoundFiles(style, volume);
        } catch (e) {
            console.warn('Lapis OSK: failed to generate click sound', e);
            pack = {default: fallback, space: fallback, backspace: fallback, enter: fallback};
        }
    }

    const styleId = settings.connect('changed::click-sound-style', rebuildPack);
    const volumeId = settings.connect('changed::click-sound-volume', rebuildPack);
    rebuildPack();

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
            const file = pack[tone] ?? pack.default ?? fallback;
            global.display.get_sound_player().play_from_file(file, 'Keyboard click', null);
        }
        return Clutter.EVENT_PROPAGATE;
    });

    return {
        destroy() {
            global.stage.disconnect(eventId);
            settings.disconnect(styleId);
            settings.disconnect(volumeId);
        },
    };
}
