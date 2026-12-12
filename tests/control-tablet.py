#!/usr/bin/python3
"""Run in a Lapis desktop session with lapis-gyro and lapis-charge on PATH."""
import runpy
import shutil
import subprocess
import tempfile
from pathlib import Path

control = runpy.run_path(shutil.which("lapis-control") or "/usr/bin/lapis-control",
                         run_name="control_test")
Adw, GLib, Gio = (control[key] for key in ("Adw", "GLib", "Gio"))
app = Adw.Application(application_id="page.lapis.ControlTest")
app.register()
window = control["Control"](app)


def wait_until(predicate):
    loop = GLib.MainLoop()
    deadline = GLib.get_monotonic_time() + 8_000_000
    def poll():
        if predicate() or GLib.get_monotonic_time() >= deadline:
            loop.quit()
            return False
        return True
    GLib.timeout_add(50, poll)
    loop.run()
    assert predicate(), "Timed out waiting for tablet hardware"


def playback(path, codec):
    subprocess.run([
        "gst-launch-1.0", "-q", "videotestsrc", "num-buffers=180", "!",
        "video/x-raw,format=NV12,width=1280,height=720,framerate=30/1",
        "!", f"v4l2{codec}enc", "!", f"{codec}parse", "!", "mp4mux",
        "!", "filesink", f"location={path}",
    ], check=True, timeout=30)
    video = control["Video"](window, Gio.File.new_for_path(str(path)))
    try:
        state = video.gst.State
        for expected in (state.PLAYING, state.PAUSED, state.PLAYING):
            wait_until(lambda: video.player.get_state(0)[1] == expected)
            assert "V4L2" in video.label.get_label(), video.label.get_label()
            video.toggle.emit("clicked")
        print(video.label.get_label(), "passed")
    finally:
        video.stop()
        video.destroy()


try:
    window.test.emit("clicked")
    wait_until(lambda: window.test.get_sensitive() and window.reload.get_sensitive())
    assert "%" in window.battery.get_title(), window.battery.get_title()
    assert "samples" in window.gyro.get_subtitle(), window.gyro.get_subtitle()
    print(window.battery.get_title(), window.gyro.get_subtitle())
    with tempfile.TemporaryDirectory() as temp:
        for codec in ("h264", "h265"):
            playback(Path(temp) / f"{codec}.mp4", codec)
finally:
    window.destroy()
