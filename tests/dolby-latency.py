#!/usr/bin/env python3
"""Offline ARM64 test. Point LADSPA_PATH at the directory with lapis_swdap.so."""
from pathlib import Path
from tempfile import TemporaryDirectory
import array
import subprocess
import wave

with TemporaryDirectory() as tmp:
    source = Path(tmp) / "input.wav"
    result = Path(tmp) / "output.wav"
    impulse = array.array("h", [0] * 96000)
    impulse[24000] = 8192
    for rate in (32000, 44100, 48000, 96000):
        with wave.open(str(source), "wb") as out:
            out.setparams((2, 2, rate, 0, "NONE", ""))
            out.writeframes(impulse.tobytes())
        for enabled, endpoint in ((1, 0), (1, 1), (1, 2), (0, 2)):
            controls = [enabled, endpoint, 3, -1, -1, -1, 0, -1, 1, 0] + [0] * 20
            subprocess.run(["applyplugin", source, result, "lapis_swdap", "lapis_swdap",
                            *map(str, controls)], check=True)
            with wave.open(str(result), "rb") as audio:
                samples = array.array("h", audio.readframes(48000))
            left = list(map(abs, samples[::2]))
            latency = left.index(max(left)) - 12000
            assert latency == (0 if rate == 96000 else 1216), (rate, enabled, endpoint, latency)
            if rate == 96000:
                assert samples == impulse
print("Dolby timing passed")
