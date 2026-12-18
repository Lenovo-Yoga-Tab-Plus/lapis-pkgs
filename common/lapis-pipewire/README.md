# PulseAudio support for Lapis

The Fedora and Arch packages build the protocol module from the same
SHA-256 pinned PipeWire release. Only pipewire-pulse searches the package
directory first. The distribution provides the server and other modules.
Rebase the patches and update both recipes and checksums with each PipeWire
release, including upstream fixes to the protocol server.

Cached samples use asynchronous scheduling for the first block. A local
drain can complete before filters and hardware finish playback, so the
stream stays linked for the graph delay reported by PipeWire. Run
`python3 check-feedback.py` on the tablet after a volume key has cached
the sample and both sinks have suspended. It measures the speaker monitor
in memory. Verify physical playback separately.

ALSA cards are published after the selected profile has been enumerated.
The Pulse reply advertises the number of successfully parsed profiles.
GNOME can connect throughout startup.

## Upgrading a manual test installation

If you used the old install-user script, remove its user service drop-in
`~/.config/systemd/user/pipewire-pulse.service.d/50-lapis-sample-drain.conf`
after installing the package. Reload the user manager and restart
pipewire-pulse when playback can be interrupted. Check the loaded module
in /proc/<pipewire-pulse PID>/maps before deleting ~/.local/lib/lapis-pulse.
