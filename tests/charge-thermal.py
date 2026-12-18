"""Check the charging policy against temporary files only."""
from pathlib import Path
from tempfile import TemporaryDirectory
import runpy

module = runpy.run_path(str(Path(__file__).resolve().parents[1] /
                           "sm8650/lapis-utils/lapis-charge-thermal"))
Controller = module["Controller"]

with TemporaryDirectory() as tmp:
    root = Path(tmp)
    state = root / "state"
    usb = root / "qcom-battmgr-usb"
    bat = root / "qcom-battmgr-bat"
    usb.mkdir()
    bat.mkdir()
    limit = bat / "charge_control_limit"
    maximum = bat / "charge_control_limit_max"
    icl = usb / "input_current_limit"
    icl.write_text("3000000")
    (usb / "current_max").write_text("3000000")
    maximum.write_text("12000000")
    limit.write_text("9000000")
    policy = Controller(root, state)

    def check(temp, expected):
        policy.update(temp)
        assert int(limit.read_text()) == expected, (temp, limit.read_text())
        assert icl.read_text() == "3000000"

    check(39000, 9000000)
    check(40000, 6000000)
    check(42000, 3000000)
    check(46000, 2000000)
    check(52000, 500000)
    policy = Controller(root, state)
    try:
        policy.update(-1000)
    except ValueError:
        pass
    assert int(limit.read_text()) == 500000
    check(49000, 500000)
    check(48999, 2000000)
    check(42999, 3000000)
    check(38999, 6000000)
    check(36999, 9000000)
    assert not state.exists()
    check(55000, 500000)
    limit.write_text("250000")
    check(55000, 250000)
    check(30000, 250000)
    limit.write_text("9000000")
    check(55000, 500000)
    maximum.write_text("3500000")
    check(30000, 3500000)
    limit.write_text("0")
    check(55000, 0)
    limit.unlink()
    try:
        policy.update(55000)
    except FileNotFoundError:
        pass
    else:
        raise AssertionError("Missing FCC endpoint did not report a failure")
    assert icl.read_text() == "3000000"
    policy = Controller(root, state)
    policy.update(55000)
    assert int(icl.read_text()) == 500000
    policy.update(30000)
    assert int(icl.read_text()) == 3000000
