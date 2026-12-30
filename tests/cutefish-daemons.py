"""Run with python3 tests/cutefish-daemons.py. Requires PyGObject."""
import os
from pathlib import Path
import runpy
import tempfile
import unittest
from unittest.mock import Mock, patch

daemon = runpy.run_path(str(Path(__file__).resolve().parents[1] /
                            "common/cutefish-compositor/lapis-cutefish-daemons"))
write_settings = daemon["CutefishGtkSync"]._write_settings
lock = daemon["acquire_instance_lock"]


class Daemons(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        env = patch.dict(os.environ, XDG_RUNTIME_DIR=tmp.name)
        env.start()
        self.addCleanup(env.stop)

    def test_keep_user_settings(self):
        path = self.root / "settings.ini"
        path.write_text("# user\n[Settings]\ngtk-theme-name=old\ngtk-user-option=42\n")
        write_settings(path, {"gtk-theme-name": "new"})
        self.assertIn("# user", path.read_text())
        self.assertIn("gtk-user-option=42", path.read_text())
        self.assertIn("gtk-theme-name=new", path.read_text())
        self.assertNotIn("old", path.read_text())

    def test_preserve_links(self):
        original = self.root / "original"
        original.write_text("unchanged")
        link = self.root / "settings.ini"
        link.symlink_to(original)
        write_settings(link, {"a": "b"})
        self.assertTrue(link.is_symlink())
        instance = self.root / "lapis-cutefish-daemons.lock"
        instance.symlink_to(original)
        self.assertIsNone(lock())
        instance.unlink()
        instance.hardlink_to(original)
        self.assertIsNone(lock())
        self.assertEqual(original.read_text(), "unchanged")

    def test_second_instance(self):
        with lock() as held:
            self.assertIsNone(lock())
            held.seek(0)
            self.assertEqual(held.read().strip(), str(os.getpid()))

    def test_unavailable_lock_state(self):
        peer = object.__new__(daemon["CutefishPenPeer"])
        peer.bus = Mock()
        peer.bus.call_sync.side_effect = daemon["GLib"].Error("unavailable")
        self.assertTrue(peer._is_locked())


if __name__ == "__main__":
    unittest.main()
