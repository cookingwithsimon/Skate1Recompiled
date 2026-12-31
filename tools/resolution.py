"""Choose a render resolution in an existing skate1.toml. Close the game first.

Xenos uses whole-number multiples of 1280x720. Native also supports 1080p.
Comments and unrelated settings are kept.
Requires Python 3.11+.
"""
import argparse
import os
from pathlib import Path
import re
import tempfile
import tomllib

PRESETS = {"720p": 1, "1080p": 1.5, "1440p": 2, "4k": 3}
SCALE_KEYS = ("draw_resolution_scale_x", "draw_resolution_scale_y")


def parse_display(value):
    if value in ("fullscreen", "window", "keep"):
        return value
    match = re.fullmatch(r"(\d{3,4})x(\d{3,4})", value)
    if not match:
        raise argparse.ArgumentTypeError("use fullscreen, window, keep or WIDTHxHEIGHT")
    size = int(match[1]), int(match[2])
    if not (640 <= size[0] <= 4095 and 480 <= size[1] <= 4095):
        raise argparse.ArgumentTypeError("window size must be from 640x480 to 4095x4095")
    return size


def plan(settings, preset, display=None):
    """Return the settings to change. None removes a key."""
    scale = PRESETS[preset]
    native = settings.get("native_gpu") and settings.get("native_gpu_present")
    if not native and preset == "1080p":
        raise ValueError("1080p requires Native rendering. Use 1440p to downsample on Xenos.")
    sdk_scale = 1 if native else scale
    changes = dict.fromkeys(SCALE_KEYS, sdk_scale)
    if native:
        changes.update(native_gpu_render_scale=int(scale * 100), scene_msaa_off=True)
    # The SDK treats its default of 2 as unset, so a stale shared value of 3
    # would otherwise override a 2x preset.
    if "resolution_scale" in settings:
        changes["resolution_scale"] = sdk_scale
    if display is None:
        display = "window" if scale == 1 else "fullscreen"
    if display == "keep":
        return changes
    # Without size overrides the guest video mode stays at 1280x720. The SDK's
    # "resolution" setting changes that mode, not the render scale.
    changes.update(fullscreen=display == "fullscreen", resolution=None,
                   window_width=None, window_height=None)
    if isinstance(display, tuple):
        changes.update(window_width=display[0], window_height=display[1])
    return changes


def edit(text, changes):
    """Apply top-level changes, refusing anything that alters another setting."""
    expected = tomllib.loads(text)
    newline = "\r\n" if "\r\n" in text else "\n"
    lines = text.splitlines(keepends=True)
    for key, value in changes.items():
        present = key in expected
        if value is None:
            expected.pop(key, None)
        else:
            expected[key] = value
        top = next((i for i, line in enumerate(lines) if line.lstrip().startswith("[")),
                   len(lines))
        rendered = str(value).lower()
        if present:
            pattern = re.compile(rf"(\s*{key}\s*=\s*)[^#\r\n]*?(\s*(?:#.*)?)", re.DOTALL)
            for i in range(top):
                match = pattern.fullmatch(lines[i])
                if match:
                    lines[i] = "" if value is None else match[1] + rendered + match[2]
                    break
        elif value is not None:
            if top and not lines[top - 1].endswith("\n"):
                lines[top - 1] += newline
            lines.insert(top, f"{key} = {rendered}{newline}")
    result = "".join(lines)
    try:
        safe = tomllib.loads(result) == expected
    except tomllib.TOMLDecodeError:
        safe = False
    if not safe:
        raise ValueError("Unsupported config layout. Edit the settings by hand")
    return result


def apply(path, preset, display=None, *, dry_run=False):
    path = path.resolve(strict=True)
    raw = path.read_bytes()
    bom = b"\xef\xbb\xbf" if raw.startswith(b"\xef\xbb\xbf") else b""
    text = raw[len(bom):].decode("utf-8")
    settings = tomllib.loads(text)
    changes = plan(settings, preset, display)
    updated = bom + edit(text, changes).encode("utf-8")
    if not dry_run and updated != raw:
        fd, temp = tempfile.mkstemp(prefix=path.name, suffix=".tmp", dir=path.parent)
        try:
            with os.fdopen(fd, "wb") as stream:
                stream.write(updated)
            os.replace(temp, path)
        except BaseException:
            Path(temp).unlink(missing_ok=True)
            raise
    return {key: value for key, value in changes.items() if settings.get(key) != value}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("preset", choices=PRESETS)
    parser.add_argument("config", type=Path, help="Path to the skate1.toml beside skate1.exe")
    parser.add_argument("--display", type=parse_display, metavar="MODE",
                        help="fullscreen, window (1280x720), WIDTHxHEIGHT or keep. "
                             "Defaults to window for 720p and fullscreen otherwise")
    parser.add_argument("--dry-run", action="store_true", help="Show changes without saving")
    args = parser.parse_args()
    try:
        changed = apply(args.config, args.preset, args.display, dry_run=args.dry_run)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    scale = PRESETS[args.preset]
    print(f"{args.preset}: {scale}x, {int(1280 * scale)}x{int(720 * scale)} render"
          f"{' (dry run)' if args.dry_run else ''}")
    for key, value in changed.items():
        print(f"  {key}: " + ("removed" if value is None else str(value).lower()))
    if not changed:
        print("  already set")


if __name__ == "__main__":
    main()
