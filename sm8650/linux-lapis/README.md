# linux-lapis

Arch package for the Lenovo Yoga Tab Plus kernel.

The source is Linus's [v7.4-rc6](https://github.com/torvalds/linux/archive/refs/tags/v7.4-rc6.tar.gz) tag archive. `0001-lenovo-tb520fu-lapis.patch` is the lapis port on that tree: the board device tree, panel, audio, fingerprint, and the DSI PHY bias mux. `makepkg` downloads the tarball and applies the patch. The built release is `7.4.0-rc6-lapis`.

The config is `arch/arm64/configs/lapis_defconfig`, with `LOCALVERSION` set to `-lapis`. The package installs the kernel, modules, and board DTB. Dracut builds the initramfs when the package is installed; `makepkg` does not.

```bash
makepkg -s
```

## Experimental double-tap wake

Arch release 11 and Fedora release 12 of the 7.4-rc6 packages include the
NT36532E gesture driver. It starts **disabled**. When enabled, the panel
retains power for touch scanning while the backlight is off. Standby drain,
folio behavior and physical wake still need measurements on each panel variant.
Other touch IRQs may wake the SoC before the driver can filter the packet.

For a supervised test, leave the folio open, keep the power button accessible
and start with the screen on. In a terminal on the tablet, run

```bash
touchdev=/sys/bus/spi/devices/spi0.0
cat "$touchdev/gesture_stats" "$touchdev/power/wakeup"
echo enabled | sudo tee "$touchdev/power/wakeup"
```

Blank the screen first. From another machine over SSH, check that
`gesture_stats` reports `armed=1`. Double-tap the screen. Verify that the
display lights up, `double_taps` increases, `armed` returns to zero, and
touch and pen still work. Repeat from suspend, then compare against a single
tap and a power-button wake. A system resume alone does not prove a double tap
was recognized. Check `touch_stats` for new SPI or firmware startup errors.

With the screen back on, restore normal sleep before testing battery drain.

```bash
echo disabled | sudo tee "$touchdev/power/wakeup"
```

The setting lasts until driver reload or reboot. If the gesture counter is
missing, the loaded driver lacks this feature. Install the matching kernel
and modules together.

To opt in on each boot, install the optional rule from the repository root
and reboot. It only applies when the Novatek driver has bound successfully
and exposes gesture support.

```bash
sudo install -m644 config/optional/90-lapis-double-tap-wake.rules /etc/udev/rules.d/
```

Remove that rule to restore the default on future boots. To disable wake
immediately as well, write `disabled` as above with the screen on.
