# linux-lapis

Arch package for the Lenovo Yoga Tab Plus kernel.

The source is Linus's [v7.4-rc6](https://github.com/torvalds/linux/archive/refs/tags/v7.4-rc6.tar.gz) tag archive. `0001-lenovo-tb520fu-lapis.patch` is the lapis port on that tree: the board device tree, panel, audio, fingerprint, and the DSI PHY bias mux. `makepkg` downloads the tarball and applies the patch. The built release is `7.4.0-rc6-lapis`.

The config is `arch/arm64/configs/lapis_defconfig`, with `LOCALVERSION` set to `-lapis`. The package installs the kernel, modules, and board DTB. Dracut builds the initramfs when the package is installed; `makepkg` does not.

```bash
makepkg -s
```

## Native variable refresh

Release 48 enables native VRR on Tianma panels at 144 Hz. Cutefish uses
120–144 Hz for fullscreen applications. Pen input inhibits adaptive timing,
and a touch watchdog fault disables it until reboot. To disable native
VRR at boot, append `panel_novatek_nt36532.native_vrr=0` to the kernel command line.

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

## TB520FU thermal policy

Lenovo's vendor init service starts thermal-engine-v2. The stock kernel's
125 °C passive placeholders on quiet-therm do not describe the operating
limits. The vendor thermal_user_case.conf maps case 0 to
thermal-engine_cpu_0.conf and thermal-engine_gpu_0.conf. Both sample
quiet-therm, with a 2 °C gap between each set point and its clear point.
The CPU sampling period is 1 second and the GPU period is 2 seconds.

| quiet-therm | A720 policies 2 and 5 (MHz) | X4 policy 7 (MHz) | GPU (MHz) |
| --- | ---: | ---: | ---: |
| 40 °C | 2630.4 | 2688 | — |
| 42 °C | 2323.2 | 2246.4 | — |
| 44 °C | 1920 | 1824 | 834 |
| 46 °C | 1612.8 | 1478.4 | 720 |
| 48 °C | 1190.4 | 1017.6 | 629 |
| 50 °C | 1190.4 | 1017.6 | 500 |

Linux pins the lower and upper cooling states at each listed cap.
The CPU zone uses the PMIC ADC thermal monitor. The quiet-gpu-therm
zone reads the same thermistor through IIO channel 0x14b using
thermal-generic-adc. Separate zones allow 1000 ms CPU and 2000 ms GPU
polling, including while cooling. The PMIC can also notify the CPU zone
on threshold crossings. Other thermal zones may impose stricter caps.
This implements the case 0 set points and limits under Linux step_wise.
Lenovo's Android thermal engine and automatic case selection are separate.

To audit CPU state indices, count down from the highest entry in each policy's stats/time_in_state,
including disabled boost entries. On the tested tablet policy 7 includes
3302400 kHz at state 0. State 7 selects 2688000 kHz.

Case 200 starts CPU mitigation at 42 °C on quiet-therm. Cases 100, 300
and 700 use 60 and 62 °C on USER_BACK_TEMP for the CPU. Only case 700
also switches GPU control to that sensor. Lenovo's model takes the larger
of the left and right back estimates computed from multiple sensors.
Those set points cannot be transferred to the raw quiet thermistor.
The case table alone does not establish which case a game selects.

The Linux Waydroid helper uses the first CPU trip and clear point to
release and rearm its optional performance-profile GPU floor. This is a
local frame-pacing policy independent of the kernel's cooling devices.
