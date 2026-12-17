#!/usr/bin/env python3
"""Check that output changes and bypass preserve the configured Dolby controls."""
from pathlib import Path
import runpy

UTILS = Path(__file__).resolve().parents[1] / "sm8650" / "lapis-utils"
dolby = runpy.run_path(str(UTILS / "lapis-dolby"))
settings = runpy.run_path(str(UTILS / "lapis-dolby-settings"))
state = dolby["default_state"]()

for profile in dolby["PROFILES"]:
    state["profile"] = profile
    assert dolby["stock_control_params"](state)["dap:Surround Boost"] == -1
    dolby["switch_endpoint"](state, "other")
    state["profile"] = profile
    external = dolby["stock_control_params"](state)
    assert external["dap:Surround Boost"] == 0
    assert external["dap:Volume Max"] == 1
    assert external["dap:Volume Leveler"] == external["dap:Dialog Amount"] == 0
    assert external["dap:Output Gain (dB)"] == dolby["chain_targets"](state)["loud"] == 3
    assert dolby["chain_targets"](state)["sp_hilb"] == 0
    dolby["switch_endpoint"](state, "speaker")

dolby["switch_endpoint"](state, "other")
state.update(external_gain=5)
assert dolby["stock_control_params"](state)["dap:Output Gain (dB)"] == 5
state["volmax_on"] = False
assert dolby["stock_control_params"](state)["dap:Output Gain (dB)"] == 0
state.update(volmax_on=True, leveler="low", dialog_level=4, surround_level=64, bypass_gain=5)
assert dolby["stock_control_params"](state)["dap:Dialog Amount"] == 4
assert dolby["stock_control_params"](state)["dap:Volume Leveler"] > 0
assert dolby["stock_control_params"](state)["dap:Surround Boost"] == 64
assert dolby["stock_control_params"](state)["dap:Output Gain (dB)"] == 0
for endpoint in ("speaker", "other", "headphone"):
    dolby["switch_endpoint"](state, endpoint)
    state["enabled"] = False
    stock = dolby["stock_control_params"](state)
    fallback = dolby["chain_targets"](state)
    expected = 5 if endpoint == "other" else 3
    assert stock["dap:Enabled"] == fallback["mix"] == 0
    assert stock["dap:Output Gain (dB)"] == fallback["loud"] == expected
    assert stock["lim:Limit (dB)"] < 0
    assert dolby["effective_surround_units"](state) == 0
    rendered = dolby["render_stock"](state)
    assert f'"Output Gain (dB)" = {expected:.2f}' in rendered
    assert 'lim:Output 1' in rendered and 'lim:Output 2' in rendered
    state["enabled"] = True
assert dolby["sanitize_endpoint_settings"]({"bypass_gain": -5})["bypass_gain"] == 0
assert dolby["sanitize_endpoint_settings"]({"bypass_gain": 24})["bypass_gain"] == 6
assert dolby["sanitize_endpoint_settings"]({"bypass_gain": None})["bypass_gain"] == 3
assert settings["parse_status"]("off\nbypass_gain=5\n")["bypass_gain"] == 5
print("Dolby controls passed")
