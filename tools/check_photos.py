"""Validate thumbnails and full JPEGs in a portable test run. Requires Pillow."""
import argparse
from io import BytesIO
from pathlib import Path
import re

from PIL import Image


def check(run, minimum):
    photos = sorted(p for p in (run / "userdata").rglob("PHOTO_*")
                    if p.is_file() and p.parent.name == p.name)
    if len(photos) < minimum:
        raise ValueError(f"Expected at least {minimum} photos, found {len(photos)}")
    distinct = set()
    for path in photos:
        data = path.read_bytes()
        sizes = []
        for match in re.finditer(b"\xff\xd8\xff", data):
            with Image.open(BytesIO(data[match.start():])) as image:
                pixels = image.convert("L")
                sizes.append(image.size)
                if pixels.getextrema()[1] == 0:
                    raise ValueError(f"{path.name} contains a black {image.size} image")
                if image.size == (640, 360):
                    distinct.add(pixels.resize((32, 18)).tobytes())
        if (175, 98) not in sizes or (640, 360) not in sizes:
            raise ValueError(f"{path.name} has unexpected JPEG sizes {sizes}")
        print(path.name, sizes)
    if len(distinct) < minimum:
        raise ValueError(f"Expected {minimum} distinct views, found {len(distinct)}")


def check_cover(run):
    path = run / "cover-0.jpg"
    with Image.open(path) as image:
        if image.format != "JPEG" or image.size != (640, 360):
            raise ValueError(f"Unexpected magazine image {image.format} {image.size}")
        low, high = image.convert("L").getextrema()
        if high == low:
            raise ValueError("Magazine cover is blank")
        print(path.name, image.size, "luminance", low, high)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run", type=Path)
    parser.add_argument("--minimum", type=int, default=1)
    parser.add_argument("--cover", action="store_true", help="Check the playtest magazine JPEG")
    args = parser.parse_args()
    if args.cover:
        check_cover(args.run)
    else:
        check(args.run, args.minimum)
