#!/usr/bin/python3
"""Exercise the controller handoff without changing a real GNOME session."""
from pathlib import Path
import runpy
from unittest.mock import Mock

path = Path(__file__).resolve().parents[1] / "sm8650/lapis-utils/lapis-control"
app = runpy.run_path(str(path), run_name="brightness_test")
Control = app["Control"]
describe = app["battery_capacity_text"]
assert describe({}) == "Unavailable"
assert describe({"state_of_health": 100}) == "Firmware health estimate 100%"
sample = describe(dict(charge_full=8254000, charge_full_design=10200000,
                       state_of_health=100, full_to_design_percent=80.92))
assert "80.9%" in sample and "100%" in sample and "8,254" in sample


class Window:
    read_brightness = Control.read_brightness
    apply_brightness = Control.apply_brightness
    brightness_busy = False
    brightness = Mock()
    power = Mock()
    notify_error = Mock()


window = Window()
for mode, action in [(1, "enable"), (0, "disable"), (2, "disable")]:
    for failure in (False, True):
        window.power.reset_mock()
        window.notify_error.reset_mock()
        window.brightness.get_selected.return_value = mode
        window.power.get_boolean.return_value = mode == 2
        calls = []

        def run(args, callback):
            calls.append(args)
            assert args[:2] == ["systemctl", "--user"]
            assert args[-1] == "lapis-autobright.service"
            if args[2] == "show":
                state = "enabled" if mode == 1 else "disabled"
                callback("UnitFileState=" + state, None)
            else:
                assert args[2:4] == [action, "--now"]
                callback(None, "failed" if failure else None)

        Control.apply_brightness.__globals__["run"] = run
        window.apply_brightness(None)
        assert len(calls) == 2 and not window.brightness_busy
        if failure:
            window.power.set_boolean.assert_not_called()
            window.notify_error.assert_called_once_with("failed")
        else:
            window.power.set_boolean.assert_called_once_with("ambient-enabled", mode == 2)
            window.brightness.set_selected.assert_called_with(mode)
