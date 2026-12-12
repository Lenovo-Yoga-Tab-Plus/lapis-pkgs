#!/usr/bin/env python3
"""Measure repeated panel frames during continuous, full-screen motion.

Run as root on a Lapis tablet with debugfs mounted. Only CRCs are read.
Start an animation before sampling. A stationary image produces repeats,
and moving overlays can hide stalls. This does not measure application FPS.
"""

import argparse
import os
from pathlib import Path
import select
import signal
import time


def measure(crc, seconds):
    previous = None
    previous_seq = None
    samples = changes = repeats = longest = gaps = 0
    deadline = time.monotonic() + seconds
    with (crc / "data").open("rb", buffering=0) as stream:
        os.set_blocking(stream.fileno(), False)
        while (remaining := deadline - time.monotonic()) > 0:
            if not select.select([stream], [], [], remaining)[0]:
                break
            row = stream.read(512)
            if row is None:
                continue
            if not row:
                break
            seq, *values = row.split()
            if not values:
                raise ValueError("Missing CRC values")
            # A sequence gap breaks the run of known identical refreshes.
            if seq != b"XXXXXXXXXX":
                current = int(seq, 16)
                if previous_seq is not None and current != previous_seq + 1:
                    gaps += 1
                    previous = None
                previous_seq = current
            samples += 1
            if previous == values:
                repeats += 1
                longest = max(longest, repeats)
            else:
                changes += int(previous is not None)
                repeats = 0
            previous = values
    if not samples:
        raise SystemExit("No CRC samples. Check that the requested CRTC is active.")
    print(f"samples={samples} changes={changes} longest_repeat={longest} gaps={gaps}")


def stop(_signal, _frame):
    raise KeyboardInterrupt


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--seconds", type=int, default=30)
    parser.add_argument("--crc", type=Path,
                        default=Path("/sys/kernel/debug/dri/0/crtc-0/crc"))
    args = parser.parse_args()
    if args.seconds <= 0:
        parser.error("Duration must be positive")
    control = args.crc / "control"
    if control.read_text().strip() not in ("", "none"):
        raise SystemExit("CRC capture is already configured")
    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGHUP, stop)
    try:
        control.write_text("auto\n")
        measure(args.crc, args.seconds)
    finally:
        control.write_text("none\n")


if __name__ == "__main__":
    main()
