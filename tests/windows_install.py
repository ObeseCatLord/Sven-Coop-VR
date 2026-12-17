import runpy
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch


installer = runpy.run_path(str(Path(__file__).resolve().parents[1] / "scripts/install-windows.py"))
install_files = installer["install_files"]
install_verified = installer["install_verified"]


class InstallerTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        root = Path(directory.name)
        self.game = root / "game"
        self.game.mkdir()
        self.sources = root / "build"
        self.sources.mkdir()
        self.names = ("openxr_loader.dll", "svenvr_openvr_api.dll", "svenvr_xr_info.exe", "SDL2.dll")
        self.files = {name: self.sources / name for name in self.names}
        for name, source in self.files.items():
            source.write_text(f"New {name}")
        (self.game / "SDL2.dll").write_text("Stock SDL")

    def fail_replace(self, *, recovery_blocked=False):
        replace = Path.replace

        def fail(source, target):
            if target == self.game / "SDL2.dll":
                raise PermissionError("SDL2.dll is locked")
            if recovery_blocked and source.parent.name == "previous" and source.name == "openxr_loader.dll":
                raise PermissionError("OpenXR loader is locked")
            return replace(source, target)

        return patch.object(Path, "replace", fail)

    def test_unowned_loader_and_replaced_adapter(self):
        adapter = self.game / "SDL2.dll"
        adapter.unlink()
        loader = self.game / "openxr_loader.dll"
        loader.write_text("Other runtime")
        with self.assertRaisesRegex(OSError, "unrecognized"):
            install_verified(self.game, self.files)
        self.assertEqual(loader.read_text(), "Other runtime")
        loader.unlink()
        install_verified(self.game, self.files)
        self.files["SDL2.dll"].write_text("Updated proxy")
        install_verified(self.game, self.files)
        self.assertEqual(adapter.read_text(), "Updated proxy")
        (self.game / "svenvr_stock_sdl2.dll").write_text("Stock SDL")
        adapter.write_text("Other proxy")
        with self.assertRaisesRegex(OSError, "unrecognized"):
            install_verified(self.game, self.files)
        self.assertEqual(adapter.read_text(), "Other proxy")

    def test_fresh_install_failure_removes_new_files(self):
        files = {"svenvr_stock_sdl2.dll": self.game / "SDL2.dll", **self.files}
        with self.fail_replace(), self.assertRaises(PermissionError):
            install_files(self.game, files)
        self.assertEqual([path.name for path in self.game.iterdir()], ["SDL2.dll"])
        self.assertEqual((self.game / "SDL2.dll").read_text(), "Stock SDL")

    def test_upgrade_failure_restores_previous_files(self):
        for name in self.names:
            (self.game / name).write_text(f"Old {name}")
        with self.fail_replace(), self.assertRaises(PermissionError):
            install_files(self.game, self.files)
        self.assertEqual({path.name for path in self.game.iterdir()}, set(self.names))
        for name in self.names:
            self.assertEqual((self.game / name).read_text(), f"Old {name}")

    def test_locked_rollback_retains_recovery_files(self):
        (self.game / "openxr_loader.dll").write_text("Old loader")
        with self.fail_replace(recovery_blocked=True), self.assertRaisesRegex(OSError, "Recovery files are in"):
            install_files(self.game, self.files)
        (staging,) = self.game.glob(".svenvr-install-*")
        self.assertEqual((staging / "previous/openxr_loader.dll").read_text(), "Old loader")
        self.assertFalse((self.game / "svenvr_xr_info.exe").exists())

    def test_install_replaces_files_and_keeps_stock(self):
        files = {"svenvr_stock_sdl2.dll": self.game / "SDL2.dll", **self.files}
        install_files(self.game, files)
        for name in self.names:
            self.assertEqual((self.game / name).read_text(), f"New {name}")
        self.assertEqual((self.game / "svenvr_stock_sdl2.dll").read_text(), "Stock SDL")


if __name__ == "__main__":
    unittest.main()
