"""Play the stock feedback sample and check its duration at the speaker sink."""
from array import array
from os import getpid
from subprocess import PIPE, Popen, check_output, run
from threading import Thread
from time import sleep


def output(*args):
    return check_output(args, text=True).strip()


sink = output('pactl', 'get-default-sink')
if sink != 'alsa_output.platform-sound.HiFi__Speaker__sink':
    raise SystemExit('Select the tablet speakers first')
if 'audio-volume-change.oga' not in output('pactl', 'list', 'samples'):
    raise SystemExit('Press a volume button to cache the original sound first')
print(output('pactl', 'list', 'short', 'sinks'))
name = f'lapis-feedback-check-{getpid()}'
samples = array('h')


def collect(stream):
    while block := stream.read(960):
        samples.frombytes(block)


with Popen(['pw-record', '--raw', '--target=0', '-P',
            f'{{ node.name={name} node.passive=true }}',
            '--format=s16', '--channels=2', '--rate=48000', '-'], stdout=PIPE) as monitor:
    reader = Thread(target=collect, args=(monitor.stdout,))
    reader.start()
    try:
        for _ in range(30):
            if name + ':input_FR' in output('pw-link', '-i'):
                break
            sleep(0.05)
        for ch in ('FL', 'FR'):
            run(['pw-link', '-P', sink + ':monitor_' + ch, name + ':input_' + ch], check=True)
        sleep(0.1)
        delays = [0.6] + [0.12] * 7 + [0.45]
        for delay in delays:
            run(['pactl', 'play-sample', 'audio-volume-change'], check=True, timeout=4)
            sleep(delay)
    finally:
        monitor.terminate()
        reader.join()

for channel in (0, 1):
    # Separate audible bursts at about -58 dBFS with a 20 ms quiet gap.
    spans = []
    for i, value in enumerate(samples[channel::2]):
        if abs(value) < 42:
            continue
        if not spans or i - spans[-1][1] > 960:
            spans.append([i, i])
        spans[-1][1] = i
    durations = [round((end - start) / 48, 1) for start, end in spans]
    print('Channel', channel, 'durations (ms)', durations)
    if len(spans) != len(delays) or any(ms < 60 for ms in durations):
        raise SystemExit('Incomplete feedback or other audio on the speaker path')
