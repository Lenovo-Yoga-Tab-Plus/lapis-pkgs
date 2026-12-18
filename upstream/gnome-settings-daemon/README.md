# GNOME keyboard backlight range

This patch targets gnome-settings-daemon 51.1. Apply it to the distribution
source package before building. It is not loaded by lapis-utils.

On the TB520FU without a keyboard LED, UPower 1.91.5 exposes KbdBacklight
and returns zero for both GetBrightness and GetMaxBrightness. The power
plugin calculates percentages using that empty range and sends an invalid
brightness when dimming. Reject the proxy before connecting its signal and
handle property and method requests as unavailable.

The patch includes a D-Bus mock for the empty range. Run the upstream
PowerPluginTestBrightness tests, including test_zero_kbd_range and
test_check_missing_kbd_brightness. The former reproduces the failure on 51.1.
