import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';

export function installFeedback(extension, settings) {
    const sounds = new Gio.Settings({schema_id: 'org.gnome.desktop.sound'});
    const click = extension.dir.get_child('click.wav');
    const helper = extension.dir.get_child('lib').get_child('haptic.py');
    const pulse = new GLib.Bytes(new Uint8Array([1]));
    let motor = null;
    let pending = false;
    let retryAt = 0;

    function stop() {
        const process = motor;
        motor = null;
        process?.get_stdin_pipe().close_async(GLib.PRIORITY_DEFAULT, null, null);
    }

    function sync() {
        if (!settings.get_boolean('vibration') || !Main.keyboard.visible ||
            Main.sessionMode.isLocked) {
            stop();
            return;
        }
        if (motor || GLib.get_monotonic_time() < retryAt)
            return;
        try {
            const process = Gio.Subprocess.new(
                ['/usr/bin/python3', '-I', helper.get_path()],
                Gio.SubprocessFlags.STDIN_PIPE);
            motor = process;
            process.wait_async(null, (proc, result) => {
                proc.wait_finish(result);
                if (motor === proc) {
                    motor = null;
                    retryAt = GLib.get_monotonic_time() + 30_000_000;
                }
            });
        } catch (e) {
            retryAt = GLib.get_monotonic_time() + 30_000_000;
            console.warn('Lapis keyboard vibration unavailable', e);
        }
    }

    function vibrate() {
        if (!motor)
            sync();
        if (!motor || pending)
            return;
        pending = true;
        const pipe = motor.get_stdin_pipe();
        pipe.write_bytes_async(pulse, GLib.PRIORITY_DEFAULT, null, (stream, result) => {
            pending = false;
            try {
                stream.write_bytes_finish(result);
            } catch {
                // The session or device may have gone away between taps.
                if (motor?.get_stdin_pipe() === stream)
                    stop();
            }
        });
    }

    const visibleId = Main.keyboard.connect('visibility-changed', sync);
    const settingId = settings.connect('changed::vibration', sync);
    sync();

    // One notification per physical press, including numeric and emoji keys.
    // Neither the sound player nor the motor helper receives the key value.
    const eventId = global.stage.connect('captured-event', (_, event) => {
        const type = event.type();
        if (type !== Clutter.EventType.TOUCH_BEGIN &&
            !(type === Clutter.EventType.BUTTON_PRESS && event.get_button() === 1 &&
              !event.is_pointer_emulated?.()))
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
            if (settings.get_boolean('vibration'))
                vibrate();
            if (settings.get_boolean('click-sound') && sounds.get_boolean('event-sounds'))
                global.display.get_sound_player().play_from_file(click, 'Keyboard click', null);
        }
        return Clutter.EVENT_PROPAGATE;
    });

    return {
        destroy() {
            global.stage.disconnect(eventId);
            Main.keyboard.disconnect(visibleId);
            settings.disconnect(settingId);
            stop();
        },
    };
}
