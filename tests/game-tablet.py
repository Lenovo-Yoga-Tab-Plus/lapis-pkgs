#!/usr/bin/python3
"""Run from an active tablet desktop with no other Game Mode session."""
import runpy
import shutil
from pathlib import Path

control = runpy.run_path(shutil.which("lapis-control"), run_name="game_test")
Adw, GLib = control["Adw"], control["GLib"]
app = Adw.Application(application_id="page.lapis.GameTest")
app.register()
touch = control["TOUCH"] / "game_mode"
config = Path.home() / ".config/lapis/pen.json"


def wait_for(predicate, message):
    deadline = GLib.get_monotonic_time() + 10_000_000
    context = GLib.MainContext.default()
    while not predicate():
        assert GLib.get_monotonic_time() < deadline, message
        context.iteration(False)
        GLib.usleep(10000)


def prop(name):
    return window.proxy.get_cached_property(name).unpack()


for exit_method in ("End", "Close"):
    window = control["Control"](app)
    window.set_default_size(400, 660)
    window.stack.set_visible_child_name("game")
    window.present()
    try:
        wait_for(lambda: window.toggle.get_sensitive(), "Performance unavailable")
        old = prop("ActiveProfile")
        assert not prop("ActiveProfileHolds"), "Another power hold is active"
        original = touch.read_text()
        saved = control["read"](config)
        window.toggle.emit("clicked")
        wait_for(lambda: window.game.cookie is not None and prop("ActiveProfile") == "performance"
                 and touch.read_text().strip() == "2", "Game Mode did not activate")
        assert window.game.inhibitor and window.game.lock
        assert not window.profile.get_sensitive()
        if exit_method == "End":
            window.toggle.emit("clicked")
        else:
            window.close()
        wait_for(lambda: window.game.cookie is None and not prop("ActiveProfileHolds")
                 and prop("ActiveProfile") == old and touch.read_text() == original,
                 "Game Mode did not restore power and input")
        assert not window.game.inhibitor and not window.game.lock
        assert control["read"](config) == saved
        print(exit_method, "restored", old, "and touch", original.strip())
    finally:
        if not window.closed:
            window.close()
