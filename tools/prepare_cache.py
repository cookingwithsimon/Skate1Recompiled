"""Prepare local 1x ReXGlue shader storage from completed portable runs.

Only shareable descriptions and guest shaders are reusable across hosts.
Keep these files with your own game. Never copy driver caches or saves.
"""
import argparse
import ctypes
from pathlib import Path
import struct
import sys

STORAGE = Path("userdata/cache/shaders/shareable")
SHADER_HEADER = bytes.fromhex("58455348 20201219")
# SDK 0.10 PipelineStoredDescription is packed differently for each API.
FORMATS = {
    "d3d12": ("45410813.scale1x1.xsh", "45410813.scale1x1.rtv.d3d12.xpso",
              bytes.fromhex("58455053 44585254 20260226"), 72),
    "vulkan": ("45410813.xsh", "45410813.fbo.vk.xpso",
               bytes.fromhex("58455053 00000000 20260228"), 68),
}


def records(path, header, size=None):
    data = path.read_bytes()
    if not data.startswith(header):
        raise ValueError(f"Unexpected SDK format in {path}")
    pos = len(header)
    while pos < len(data):
        if len(data) - pos < 12:
            raise ValueError(f"Truncated record in {path}")
        key, packed = struct.unpack_from("<QI", data, pos)
        length = size or 12 + (packed & 0x7fffffff) * 4
        if length <= 12 or pos + length > len(data):
            raise ValueError(f"Invalid record size in {path}")
        yield key, data[pos:pos + length]
        pos += length


def vulkan_records(path, header, target_stride):
    # ReXGlue 0.10 uses the same version tag for both ABIs. MS bitfields
    # reserve a full 32-bit word for the last 13 bits before render_targets.
    # Linux Clang packs these into 16 bits. Check hashes before repacking.
    lib = ctypes.CDLL("libxxhash.so.0")
    hash64 = lib.XXH3_64bits
    hash64.argtypes = [ctypes.c_char_p, ctypes.c_size_t]
    hash64.restype = ctypes.c_uint64
    length = path.stat().st_size - len(header)
    for stride in (66, 68):
        if length % stride:
            continue
        rows = list(records(path, header, stride))
        if not all(hash64(row[8:], stride - 8) == key for key, row in rows):
            continue
        for key, row in rows:
            if stride == 68 and row[50:52] != b"\0\0":
                raise ValueError(f"Unexpected Vulkan bitfield padding in {path}")
            if stride != target_stride:
                body = row[8:50] + bytes(target_stride - 66) + row[stride - 16:]
                key = hash64(body, len(body))
                row = struct.pack("<Q", key) + body
            yield key, row
        return
    raise ValueError(f"Invalid Vulkan pipeline length or hash in {path}")


def prepare(backend, sources, output, *, linux=False):
    shader, pipeline, header, size = FORMATS[backend]
    shaders, pipelines = {}, {}
    for source in sources:
        if not (source / "portable.txt").is_file():
            raise ValueError(f"Expected a portable run at {source}")
        for name, magic, stride, merged in ((shader, SHADER_HEADER, None, shaders),
                                            (pipeline, header, size, pipelines)):
            path = source / STORAGE / name
            rows = (vulkan_records(path, magic, 66) if linux and backend == "vulkan" and stride
                    else records(path, magic, stride))
            for key, record in rows:
                if merged.setdefault(key, record) != record:
                    raise ValueError(f"Conflicting records in {source / name}")
    if not pipelines:
        raise ValueError("No graphics pipelines found")
    for record in pipelines.values():
        vertex, pixel = struct.unpack_from("<Q8xQ", record, 8)
        if vertex not in shaders or (pixel and pixel not in shaders):
            raise ValueError("Missing shader for a cached pipeline")

    dest = output / STORAGE
    if any((dest / name).exists() for name in (shader, pipeline)):
        raise ValueError(f"Refusing to overwrite an existing cache in {dest}")
    dest.mkdir(parents=True, exist_ok=True)
    for name, magic, merged in ((shader, SHADER_HEADER, shaders), (pipeline, header, pipelines)):
        with (dest / name).open("xb") as stream:
            stream.write(magic)
            stream.writelines(merged.values())
    (output / "portable.txt").touch(exist_ok=True)
    return len(shaders), len(pipelines)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("backend", choices=FORMATS)
    parser.add_argument("output", type=Path)
    parser.add_argument("sources", nargs="+", type=Path)
    args = parser.parse_args()
    try:
        counts = prepare(args.backend, args.sources, args.output, linux=sys.platform == "linux")
    except (ValueError, OSError) as error:
        parser.error(str(error))
    print(f"Prepared {counts[0]} shaders and {counts[1]} pipelines in {args.output}")
