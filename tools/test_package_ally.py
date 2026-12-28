import tarfile
import tempfile
import tomllib
import unittest
from pathlib import Path

from package_ally import BINARIES, NAME, package


class AllyPackageTests(unittest.TestCase):
    def test_archive_only_stages_the_release_and_portable_settings(self):
        with tempfile.TemporaryDirectory() as tmp:
            build = Path(tmp)
            out = build / "package.tar.gz"
            for name in BINARIES:
                (build / name).write_bytes(b"\x7fELF\x02\x01" + bytes(12) + b"\x3e\x00")
            (build / "playtest.txt").touch()
            (build / "userdata").mkdir()
            (build / "userdata/save").touch()
            package(build, out, [])
            with tarfile.open(out) as tar:
                paths = set(tar.getnames())
                for name in (*BINARIES, "portable.txt", "run.sh"):
                    self.assertIn(f"{NAME}/{name}", paths)
                self.assertNotIn(f"{NAME}/playtest.txt", paths)
                self.assertNotIn(f"{NAME}/userdata/save", paths)
                for name in ("skate1", "run.sh"):
                    self.assertTrue(tar.getmember(f"{NAME}/{name}").mode & 0o100)
                self.assertNotIn(b"\r", tar.extractfile(f"{NAME}/run.sh").read())
                config = tomllib.load(tar.extractfile(f"{NAME}/skate1.toml"))
                self.assertEqual(config["gpu_backend"], "vulkan")
                self.assertEqual(config["input_backend"], "sdl")
                self.assertFalse(config["mnk_mode"])
                self.assertEqual(config["game_data_root"], "game")
                self.assertEqual(config["frame_rate_cap"], 30)
                self.assertFalse(any(k.startswith("d3d12_") for k in config))

    def test_refuses_a_windows_executable(self):
        with tempfile.TemporaryDirectory() as tmp:
            build = Path(tmp)
            (build / "skate1").write_bytes(b"MZ")
            with self.assertRaises(ValueError):
                package(build, build / "package.tar.gz", [])
