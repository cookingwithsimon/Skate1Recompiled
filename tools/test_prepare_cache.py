import struct
import sys
import tempfile
import unittest
from pathlib import Path

import prepare_cache as cache


class CacheTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.dest = self.root / "output"

    def source(self, backend, key, vertex=1):
        folder = self.root / str(key)
        storage = folder / cache.STORAGE
        storage.mkdir(parents=True)
        (folder / "portable.txt").touch()
        (folder / "private-save").touch()
        shader, pipeline, header, stride = cache.FORMATS[backend]
        (storage / shader).write_bytes(cache.SHADER_HEADER +
                                       struct.pack("<QII", 1, 1, 42))
        record = struct.pack("<QQ", key, vertex).ljust(stride, b"\0")
        (storage / pipeline).write_bytes(header + record)
        return folder

    def test_merge_preserves_unique_records_only(self):
        for backend in cache.FORMATS:
            first = self.source(backend, 2 if backend == "vulkan" else 4)
            other = self.source(backend, 3 if backend == "vulkan" else 5)
            sources = [first, first, other]
            self.assertEqual(cache.prepare(backend, sources, self.dest), (1, 2))
            with self.assertRaises(ValueError):
                cache.prepare(backend, sources, self.dest)
            self.assertFalse((self.dest / "private-save").exists())
            shader, pipeline, header, stride = cache.FORMATS[backend]
            self.assertEqual((self.dest / cache.STORAGE / pipeline).stat().st_size,
                             len(header) + 2 * stride)
            self.assertEqual((self.dest / cache.STORAGE / shader).read_bytes(),
                             (first / cache.STORAGE / shader).read_bytes())

    def test_malformed_and_orphaned_records_leave_no_seed(self):
        source = self.source("d3d12", 2, vertex=100)
        shader = source / cache.STORAGE / cache.FORMATS["d3d12"][0]
        for content in (shader.read_bytes(), b"wrong format", shader.read_bytes()[:-1]):
            shader.write_bytes(content)
            with self.assertRaises(ValueError):
                cache.prepare("d3d12", [source], self.dest)
            self.assertFalse(self.dest.exists())

    @unittest.skipUnless(sys.platform == "linux", "Linux packaging requires libxxhash")
    def test_windows_to_linux_vulkan_layout_and_hash(self):
        path = self.root / "example.xpso"
        header = cache.FORMATS["vulkan"][2]
        win = struct.pack("<Q", 0x3b1f129ebd6dc911) + b"A" * 42 + bytes(2) + b"B" * 16
        linux = struct.pack("<Q", 0x6bee13f51b804380) + b"A" * 42 + b"B" * 16
        for record in (win, linux):
            path.write_bytes(header + record)
            rows = list(cache.vulkan_records(path, header, 66))
            self.assertEqual(rows, [(0x6bee13f51b804380, linux)])
        path.write_bytes(header + win[:-1] + b"C")
        with self.assertRaises(ValueError):
            list(cache.vulkan_records(path, header, 66))
