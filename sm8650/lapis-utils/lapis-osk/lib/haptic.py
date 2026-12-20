"""Play a short force-feedback effect for each anonymous pulse on stdin."""

import fcntl
import os
from pathlib import Path
import struct
import time


def motor():
    for path in Path('/sys/class/input').glob('event*/device/name'):
        try:
            if path.read_text().strip() == 'qcom-hv-haptics':
                return os.open('/dev/input/' + path.parents[1].name,
                               os.O_RDWR | os.O_NONBLOCK)
        except FileNotFoundError:
            continue
    raise FileNotFoundError('No Lapis haptic motor')


def run():
    fd = motor()
    try:
        # Linux arm64 struct ff_effect, FF_CONSTANT, allocate a new ID.
        effect = bytearray(48)
        struct.pack_into('<HhHHHH', effect, 0, 0x52, -1, 0, 0, 0, 12)
        struct.pack_into('<h', effect, 16, 0x1800)
        fcntl.ioctl(fd, 0x40304580, effect)  # EVIOCSFF
        effect_id, = struct.unpack_from('<h', effect, 2)
        pulse = struct.pack('qqHHi', 0, 0, 0x15, effect_id, 1)  # EV_FF
        last = 0
        while os.read(0, 256):
            now = time.monotonic()
            if now - last >= 0.035:
                try:
                    os.write(fd, pulse)
                except BlockingIOError:
                    continue
                last = now
    finally:
        os.close(fd)  # The kernel releases the uploaded effect.


if __name__ == '__main__':
    try:
        run()
    except OSError as error:
        raise SystemExit(f'Lapis keyboard vibration unavailable: {error}') from None
