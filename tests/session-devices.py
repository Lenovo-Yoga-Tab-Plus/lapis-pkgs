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
a.last_tick -= 0.5
a.step()
method, args, *_ = a.display.call_sync.call_args.args
serial, connector, value = args.unpack()
assert method == "SetBacklight" and (serial, connector) == (2, "DSI-1")
assert 644 < value <= 2047
a.settings.get_boolean.return_value = True
a.step()
assert not a._light_claimed
a.settings.get_boolean.return_value = False
props["PowerSaveMode"] = GLib.Variant("i", 3)
a.step()
assert not a._light_claimed
assert a.display.call_sync.call_count == 1
