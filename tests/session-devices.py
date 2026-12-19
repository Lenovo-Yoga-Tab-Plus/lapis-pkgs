"""Exercise desktop device ownership without a physical panel or keyboard."""
import io
from pathlib import Path
import runpy
from unittest.mock import Mock

from gi.repository import GLib

utils = Path(__file__).resolve().parents[1] / "sm8650/lapis-utils"
Folio = runpy.run_path(str(utils / "lapis-osk-sync"))["Folio"]
AutoBright = runpy.run_path(str(utils / "lapis-autobright"))["AutoBright"]

for initial in range(3):
    folio = Folio(io.StringIO('Name="Lenovo TB520FU Keyboard"'))
    folio.mode = initial
    folio.property_call = lambda *_: GLib.Variant("(i)", (folio.mode,))
    folio.set_property = lambda key, _, value: setattr(folio, key, value)
    folio.appeared(None, None, "kwin")
    assert folio.mode == 0
    folio.sync()
    folio.devices = io.StringIO("")
    folio.sync()
    assert folio.mode == initial

a = AutoBright.__new__(AutoBright)
a.session = Mock()
a.session.get_cached_property.return_value = GLib.Variant("b", True)
a.settings = Mock()
a.settings.get_boolean.return_value = False
a.display = Mock()
a.proxy = Mock()
a._light_claimed = False
a.offset = 0
a.reset_tracking()
a.proxy.get_cached_property.side_effect = {
    "LightLevel": GLib.Variant("d", 5000),
    "HasAmbientLight": GLib.Variant("b", True),
}.get
panel = {"connector": GLib.Variant("s", "DSI-1"), "active": GLib.Variant("b", True),
         **{k: GLib.Variant("i", v) for k, v in dict(min=20, max=2047, value=644).items()}}
props = {"Backlight": GLib.Variant("(uaa{sv})", (2, [panel])),
         "PowerSaveMode": GLib.Variant("i", 0)}
a.display.get_cached_property.side_effect = props.get
AutoBright.step.__globals__["panel_level"] = lambda *_: 644
a.last_tick -= 0.5
a.step()
method, args, *_ = a.display.call_sync.call_args.args
serial, connector, value = args.unpack()
assert method == "SetBacklight" and (serial, connector) == (2, "DSI-1")
assert 644 < value <= 644 + round(2047 * 0.06 * 0.51)
a.settings.get_boolean.return_value = True
a.step()
assert not a._light_claimed
a.settings.get_boolean.return_value = False
props["PowerSaveMode"] = GLib.Variant("i", 3)
a.step()
assert not a._light_claimed
assert a.display.call_sync.call_count == 1

# Repeated brief changes must never accumulate into a sustained change.
a.reset_tracking()
a.last_tick = 0
assert a.update_anchor(5, 0)
for tick, lux in enumerate(([55] * 9 + [5] * 3) * 4, 1):
    assert not a.update_anchor(lux, tick / 2)
    a.last_tick = tick / 2
assert a.anchor == 5
for tick in range(49, 65):
    accepted = a.update_anchor(55, tick / 2)
    a.last_tick = tick / 2
    if accepted:
        break
assert accepted and tick >= 61 and 50 < a.anchor <= 55
assert not a.update_anchor(5000, a.last_tick + 0.5)
assert not a.update_anchor(55, a.last_tick + 1)

# A greeter may have changed the panel while Mutter retained the old value.
a.pause()
props["PowerSaveMode"] = GLib.Variant("i", 0)
a.session.get_cached_property.return_value = GLib.Variant("b", False)
a.step()
assert not a._light_claimed and a.display.call_sync.call_count == 1
a.session.get_cached_property.return_value = GLib.Variant("b", True)
AutoBright.step.__globals__["panel_level"] = lambda *_: 198
a.step()
assert 198 <= a.display.call_sync.call_args.args[1].unpack()[2] < 205
assert a.offset == 0
