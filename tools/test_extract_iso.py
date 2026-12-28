import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


class ExtractionTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.iso = Path(temp.name) / "disc.iso"
        self.out = Path(temp.name) / "game"
        with self.iso.open("wb") as f:
            f.seek(32 * 2048)
            f.write(b"MICROSOFT*XBOX*MEDIA" + struct.pack("<II", 33, 2048))
            f.seek(33 * 2048)
            f.write(struct.pack("<HHIIBB", 0, 0, 34, 4, 0, 4) + b"test")
            f.seek(34 * 2048)
            f.write(b"data")

    def extract(self, *args):
        return subprocess.run(
            [sys.executable, Path(__file__).with_name("extract_iso.py"),
             self.iso, self.out, *args],
            capture_output=True, text=True, timeout=5,
        )

    def test_list_and_extract(self):
        result = self.extract("--list")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("4 test", result.stdout)
        self.assertFalse(self.out.exists())
        result = self.extract()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual((self.out / "test").read_bytes(), b"data")

    def test_short_file_preserves_existing_output(self):
        self.out.mkdir()
        dst = self.out / "test"
        dst.write_bytes(b"original")
        with self.iso.open("r+b") as f:
            f.truncate(34 * 2048 + 3)
        result = self.extract()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Unexpected end of ISO", result.stderr)
        self.assertIn("test", result.stderr)
        self.assertEqual(dst.read_bytes(), b"original")

    def test_short_directory_entry(self):
        with self.iso.open("r+b") as f:
            f.truncate(33 * 2048 + 15)
        result = self.extract("--list")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Unexpected end of ISO", result.stderr)


if __name__ == "__main__":
    unittest.main()
