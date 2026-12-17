# Cached sound playback on Fedora 45

The patch targets PipeWire 1.6.12, commit
`d3069f761fe7d6e54980d55d59de22ce8cdf6bb4`. It changes cached PulseAudio
sample playback, including the volume feedback event. It leaves ordinary
media streams and the sound theme alone.

Asynchronous scheduling lets the producer prepare the first block before
the consumer takes it. At the end, the stream adapter's drained callback
can arrive while the downstream graph still holds audio. Keep the link
alive for the delay reported by the graph. Only request drain once and
ignore duplicate callbacks. A resumed stream must not cancel the pending
completion timer.

## Rebuild and apply

On the matching Fedora aarch64 system, install the compiler, Meson,
Ninja, patchelf, dbus-devel, avahi-devel and glib2-devel. From this
directory, using a clean checkout of that PipeWire commit at `$src`, run

```sh
git -C "$src" apply "$PWD/0001-pulse-drain-cached-samples.patch"
meson setup "$src/full" "$src" --prefix=/usr --libdir=lib64 --buildtype=release \
    -Dauto_features=disabled -Ddbus=enabled -Dgsettings=enabled \
    -Davahi=enabled -Dflatpak=enabled -Dsession-managers=[]
ninja -C "$src/full" src/modules/libpipewire-module-protocol-pulse.so
./install-user "$src/full/src/modules"
systemctl --user restart pipewire-pulse
```

Restarting disconnects active PulseAudio clients. The user service falls
back to the distribution module when the vendor module, executable or
PipeWire library changes. Rebase and retest before enabling a new build.
This is a device installation, separate from the distribution image builds.

## Verify

With the tablet speakers selected and other audio stopped, press a volume
button once to cache the event. Wait for both sinks to suspend, then run
`python3 check-feedback.py`. The check plays the original sound nine times
and measures the speaker monitor in memory. It does not use the microphone.
Check actual speaker playback separately.

## Remove

```sh
rm ~/.config/systemd/user/pipewire-pulse.service.d/50-lapis-sample-drain.conf
systemctl --user daemon-reload
systemctl --user restart pipewire-pulse
```
