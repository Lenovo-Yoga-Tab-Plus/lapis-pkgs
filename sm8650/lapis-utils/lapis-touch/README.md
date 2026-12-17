# Lapis Touch

The taskbar combines GNOME’s workspace control, shortcuts, system
readings, apps, clock and status menus. It borrows the native indicators
while enabled and returns them to the top panel when disabled. System
readings appear when a matching indicator is installed and space permits.

Windows minimize toward their taskbar icons. For grouped apps the folder
is the target. Apps on another page use the corresponding page arrow.
When the taskbar is collapsed, windows minimize toward the reveal grip.

Swipe anywhere on the bar, including icons and the clock. A short inward
swipe enters Overview. A longer swipe opens All Apps. Reverse before
release to cancel. Swipe along the bar to change workspaces. Configure
these actions in Shortcuts. Finger tracking uses the default pair of
inward actions with animations enabled on supported Shell versions.
Other configurations act on release.

Tap empty space for tablet tools, or hold the Overview button when the
bar is full. Tap the clock for Calendar and the status icons for Quick
Settings. Tap the grid button for All Apps.

## Dock

Choose **Tablet dock → Taskbar position** to place the bar at the bottom,
top, left or right. Side bars use compact Calendar and Quick Settings
buttons in place of wide panel indicators. The floating and compact
layouts align to the start, center or end of the chosen edge.

Choose **Touch targets → Custom** to enter a size from 32 to 96 logical
pixels. Icons and spacing have separate controls under Customize.
The portrait override can use the same custom value or a preset.

- Tap a pin to launch an app or cycle its windows. Hold for a preview,
  window controls, and pin options. For an app drag, pause on its icon
  for about a quarter second, then start moving before the menu opens.
  Drag inward to minimize its first window. Drag across pins to reorder them or onto a folder to join it.
  Create a folder by holding a pin and choosing one of the three folders.
- Drag an app with an open window up to either side of the screen to tile
  it. This sends the default Super+Left or Super+Right shortcut after
  verifying focus. Custom window manager shortcuts may behave differently.
- Always visible reserves space along the chosen edge. Auto-hide uses the inactivity
  delay. Intellihide watches windows on the current workspace. Tap or
  swipe inward from the grip to reveal the dock. Swipe toward the edge
  of the screen to collapse it in automatic modes. The visible grip
  has a 24-pixel touch area. In full-screen apps, tap the grip or swipe
  inward from it to show the dock until the hide delay expires.
- The system keyboard fits alongside the taskbar and keeps it visible while
  typing. Tap the keyboard shortcut again to dismiss it. The lock screen and
  explicit app profiles take precedence. Game mode leaves a small grip centered
  along the selected edge, even in windowed games. Tap it or swipe inward
  to reveal the taskbar until the hide delay expires. To exit Game mode,
  tap empty taskbar space and select Game mode, or use Preferences.
- Customize includes a schematic preview, portrait overrides, and optional
  workspace buttons. On narrow screens, side controls and workspace buttons
  give way to app icons. Badges depend on notifications exposed by Shell.
- Enter comma-separated desktop IDs such as org.gnome.Papers.desktop in
  Profiles. Reading mode temporarily changes internal display brightness.
  Manual adjustments during reading take precedence when leaving the mode.
- Blur uses the wallpaper under the taskbar. Turning it off restores a
  solid theme background. Adaptive blur reduces the radius when the battery
  is at or below 20% and the tablet is not charging.

## Floating text actions

Tap the round keyboard button to show Select All, Cut, Copy, Paste and
Keyboard. Drag the button to move it. Tap outside the strip to dismiss it.
The edit buttons send Ctrl+A, Ctrl+X, Ctrl+C and Ctrl+V to the focused
application. Applications with different shortcuts, including terminals,
may interpret these differently. The strip never reads the clipboard.

Keyboard opens or closes GNOME’s on-screen keyboard. If needed, the button
temporarily enables the screen keyboard until you dismiss it. The button
stays above apps, Overview and All Apps, even when Game mode hides the
dock. It stays off the lock and login screens. Turn it off or reset its
position under Customize → Tablet tools.

## Tablet tools

Drag a tool by its title. Keys provides a basic Latin keyboard with a
split layout option and width controls. Use the system keyboard for IMEs.
On the touchpad, tap with two fingers to right-click, slide two fingers to
scroll, or pinch for Ctrl+plus/minus. Drag toggles the primary mouse button
and releases it when the panel closes. Levels requires wpctl for volume.

Clipboard history is off by default. If enabled, it can include sensitive
text. It retains up to ten entries of at most 4096 characters in memory.
Choosing one copies it again. Locking, disabling, clearing or reaching the
inactivity timeout clears this list. It does not erase the system clipboard.

## Quick Settings

Choose GNOME’s default layout or three through six columns. Use the arrows
to reorder tiles and the switches to hide them. GNOME still controls which
devices are available. The system header stays in place. Turn off Stretch
volume and brightness to use each slider’s original width. Disabling Lapis
Touch restores the original grid.

## Checks

Run `gjs -m gestures.test.gjs` and `glib-compile-schemas --strict --dry-run schemas`.
From the repository root, run `bash tests/touch-lifecycle.sh` on a machine
with GNOME Shell and headless Wayland support. This checks immediate tool
dismissal, panel opening, Quick Settings layout, keyboard placement and shutdown on a private session bus.

For a Shell update, test switching from both collapsed modes to Always
visible with a maximized window. Confirm the window ends at the dock and
the dock stays visible past the delay. Check Overview, All Apps and a
canceled swipe. Replacing files during a session leaves the running JS
cached until the next sign-in. Keep old schema keys during upgrades.
