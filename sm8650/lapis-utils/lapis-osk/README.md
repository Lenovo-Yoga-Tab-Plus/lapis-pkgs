# Lapis OSK (`osk@lapis`)

Tablet-optimized GNOME Shell on-screen keyboard extension for the Lenovo Yoga Tab Plus (TB520FU).

## Features
- **Full PC layout**: Esc, F1–F12, PrtSc, Ins, Del, number row, Tab, Caps Lock, two Shifts, Ctrl, Super, Alt, Menu, Home/PgUp/PgDn/End and arrows.
- **PC behaviour**: Ctrl/Super/Alt stick until the next key (tap Super twice to send it alone), Shift works with Tab and arrows, held keys repeat.
- **Number, digit and phone fields** keep GNOME's numeric pads.
- **Toolbar**: Paste, emoji, language, one-handed docking, settings, hide.
- **Auto light/dark theme**: Follows GNOME's color-scheme by default (`auto`), or force `lapis-dark`, `lapis-light`, or `stock`.
- **Full-width non-letterboxed grid**: Fills tablet screen width cleanly and restores stock `AspectContainer` behavior on disable.

## Touch input

On Wayland, some apps send GNOME a text cursor without requesting the
keyboard. Lapis opens it when a completed tap and a new text cursor belong
to the same focused window. It respects the app’s request to suppress the
keyboard. GNOME handles typing and dismissal.

### XWayland

In touch mode, tapping a focused editable control opens the keyboard. Lapis
uses GNOME's accessibility focus events, the app process and field bounds.
It never reads the field contents. Scrolling, mouse clicks and taps on
non-editable controls do not request the keyboard. GNOME handles key delivery.

Apps that don't expose editable fields through AT-SPI, or whose fields run
in a separate process, may need the manual keyboard button. Lapis does
not change desktop accessibility settings to enable this integration.
