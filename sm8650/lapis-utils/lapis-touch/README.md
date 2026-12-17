# Lapis Touch

Tap the handle for tablet tools. The button immediately to its left opens
Overview. The grid button opens All Apps. A short upward swipe enters
Overview, a longer swipe opens All Apps, and reversing the gesture before
release cancels it. Choose different actions in Shortcuts. Finger tracking
uses the default pair of upward actions when animations are enabled and
Shell provides the gesture API. Other configurations act on release.

## Dock

- Tap a pin to launch an app or cycle its windows. Swipe up from an app to
  minimize its first window. Hold for a preview, window controls, and pin
  options. Drag across pins to reorder them or onto a folder to join it.
  Create a folder by holding a pin and choosing one of the three folders.
- Drag an app with an open window up to either side of the screen to tile
  it. This sends the default Super+Left or Super+Right shortcut after
  verifying focus. Custom window manager shortcuts may behave differently.
- Always visible reserves the dock height. Auto-hide uses the inactivity
  delay. Intellihide watches windows on the current workspace. Tap or
  swipe up on the small tab to reveal the dock. Swipe down on the handle
  to collapse it in automatic modes. The tab reserves its own height.
- The lock screen, on-screen keyboard, full-screen option and explicit
  app profiles take precedence. Game mode hides the dock outside Overview.
  To exit, open Overview and tap the handle, or use Preferences.
- Customize includes a schematic preview, portrait overrides, and optional
  workspace buttons. On narrow screens, side controls and workspace buttons
  give way to app icons. Badges depend on notifications exposed by Shell.
- Enter comma-separated desktop IDs such as org.gnome.Papers.desktop in
  Profiles. Reading mode temporarily changes internal display brightness.
  Manual adjustments during reading take precedence when leaving the mode.
  Adaptive blur samples GPU frequency on focus changes. It also responds
  to battery changes. Frequency is only a proxy for graphics demand.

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

## Checks

Run `gjs -m gestures.test.gjs` and `glib-compile-schemas --strict --dry-run schemas`.
For a Shell update, test switching from both collapsed modes to Always
visible with a maximized window. Confirm the window ends at the dock and
the dock stays visible past the delay. Check Overview, All Apps and a
canceled swipe. Replacing files during a session leaves the running JS
cached until the next sign-in. Keep old schema keys during upgrades.
