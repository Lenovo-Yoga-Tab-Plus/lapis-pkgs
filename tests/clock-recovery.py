#!/usr/bin/python3
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import Mock
import runpy

clock = runpy.run_path(str(Path(__file__).resolve().parents[1] / "sm8650/lapis-utils/lapis-clock"))
g = clock["save"].__globals__
with TemporaryDirectory() as tmp:
    root = Path(tmp)
    g.update(RTC=root, STAMP=root/"stamp", SAMPLE=root/"sample", TIMESYNC=root/"sync",
             time=Mock(), set_rtc=Mock(), ntp_synchronized=lambda: False)
    epoch = 1800000000
    g["time"].time.return_value = epoch
    raw = root / "raw_seconds"
    raw.write_text("500")
    clock["save"]()
    assert not g["SAMPLE"].exists()
    g["ntp_synchronized"] = lambda: True
    clock["save"]()
    assert clock["counter_epoch"](550) == epoch + 50
    assert clock["counter_epoch"](490) is None
    assert clock["counter_epoch"](2**32) is None
    g["set_rtc"].reset_mock()
    raw.write_text("1000")
    clock["restore"]()
    g["time"].clock_settime.assert_called_once_with(g["time"].CLOCK_REALTIME, epoch + 500)
    g["set_rtc"].assert_called_once()
    g["SAMPLE"].write_text("bad data")
    assert clock["counter_epoch"](550) is None

    g["SAMPLE"].unlink()
    raw.unlink()
    g["RTCINFO"] = root / "RTCInfo"
    g["RTCINFO"].write_bytes(bytes(4) + (epoch - 500 - g["GPS_EPOCH"]).to_bytes(4, "little") + bytes(8))
    (root / "since_epoch").write_text(str(epoch))
    assert clock["sample_counter"](epoch) == 500
    assert clock["sample_counter"](epoch + 30) is None
