import argparse
import tempfile
import tomllib
import unittest
from pathlib import Path

import resolution

SHIPPED = Path(__file__).resolve().parents[1] / "config/skate1.runtime.toml"


class ResolutionTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name) / "skate1.toml"

    def write(self, text):
        self.path.write_bytes(text.encode("utf-8"))

    def load(self):
        return tomllib.loads(self.path.read_text(encoding="utf-8"))

    def test_shipped_defaults_are_1x_and_round_trip(self):
        original = SHIPPED.read_bytes()
        self.path.write_bytes(original)
        self.assertEqual(resolution.apply(self.path, "720p"), {})
        self.assertEqual(self.path.read_bytes(), original)
        before = self.load()
        for preset, scale in (("1440p", 2), ("4k", 3)):
            resolution.apply(self.path, preset)
            self.assertEqual(self.load(), before | dict(
                draw_resolution_scale_x=scale, draw_resolution_scale_y=scale, fullscreen=True))
        resolution.apply(self.path, "720p")
        self.assertEqual(self.path.read_bytes(), original)

    def test_window_sizes_and_keep(self):
        self.write("fullscreen = true\nresolution = '4k'\n")
        resolution.apply(self.path, "1440p", (1920, 1080))
        sized = self.load()
        self.assertEqual(sized, dict(fullscreen=False, draw_resolution_scale_x=2,
                                     draw_resolution_scale_y=2, window_width=1920,
                                     window_height=1080))
        resolution.apply(self.path, "4k", "keep")
        self.assertEqual(self.load(), sized | dict(draw_resolution_scale_x=3,
                                                   draw_resolution_scale_y=3))
        resolution.apply(self.path, "4k", "window")
        self.assertEqual(self.load(), dict(fullscreen=False, draw_resolution_scale_x=3,
                                           draw_resolution_scale_y=3))

    def test_stale_shared_scale_is_aligned(self):
        self.write("resolution_scale = 3\n")
        resolution.apply(self.path, "1440p", "keep")
        self.assertEqual(set(self.load().values()), {2})

    def test_comments_line_endings_bom_and_tables_survive(self):
        self.write("﻿# mine\r\nfullscreen = false  # note\r\n\r\n[other]\r\n"
                   "draw_resolution_scale_x = 9\r\n")
        resolution.apply(self.path, "1440p")
        self.assertEqual(self.path.read_bytes().decode("utf-8"),
                         "﻿# mine\r\nfullscreen = true  # note\r\n\r\n"
                         "draw_resolution_scale_x = 2\r\ndraw_resolution_scale_y = 2\r\n"
                         "[other]\r\ndraw_resolution_scale_x = 9\r\n")

    def test_missing_final_newline(self):
        self.write("vsync = true")
        resolution.apply(self.path, "4k", "keep")
        self.assertEqual(self.load(), dict(vsync=True, draw_resolution_scale_x=3,
                                           draw_resolution_scale_y=3))

    def test_unsafe_or_invalid_config_is_untouched(self):
        for text in ("fullscreen = \n", "'fullscreen' = false\n",
                     "note = '''\nfullscreen = false\n'''\nfullscreen = false\n"):
            self.write(text)
            with self.assertRaises(ValueError):
                resolution.apply(self.path, "1440p")
            self.assertEqual(self.path.read_bytes(), text.encode())
            self.assertEqual(list(self.path.parent.iterdir()), [self.path])

    def test_dry_run_and_missing_file(self):
        self.write("fullscreen = false\n")
        self.assertIn("fullscreen", resolution.apply(self.path, "4k", dry_run=True))
        self.assertEqual(self.load(), dict(fullscreen=False))
        self.path.unlink()
        with self.assertRaises(FileNotFoundError):
            resolution.apply(self.path, "4k")
        self.assertFalse(self.path.exists())

    def test_native_scales_scene_once(self):
        self.write("native_gpu = true\nnative_gpu_present = true\nresolution_scale = 3\n"
                   "scene_msaa_off = false\nnative_aa = 2\n")
        for preset, percent in (("4k", 300), ("1080p", 150), ("1440p", 200), ("720p", 100)):
            resolution.apply(self.path, preset, "keep")
            self.assertEqual(self.load(), dict(native_gpu=True, native_gpu_present=True,
                draw_resolution_scale_x=1, draw_resolution_scale_y=1, resolution_scale=1,
                scene_msaa_off=True, native_aa=2, native_gpu_render_scale=percent))

    def test_xenos_rejects_fractional_scale(self):
        self.write("native_gpu = false\n")
        with self.assertRaisesRegex(ValueError, "Native"):
            resolution.apply(self.path, "1080p")
        self.assertEqual(self.load(), dict(native_gpu=False))

    def test_display_parser(self):
        self.assertEqual(resolution.parse_display("2560x1440"), (2560, 1440))
        for value in ("639x480", "4096x2160", "wide", "0x0"):
            with self.assertRaises(argparse.ArgumentTypeError):
                resolution.parse_display(value)


if __name__ == "__main__":
    unittest.main()
