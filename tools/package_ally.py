"""Package a native Linux x86-64 release for a personal Ally playtest."""
import argparse
import json
from pathlib import Path
import shutil
import tarfile
import tempfile
import tomllib

from prepare_cache import prepare

ROOT = Path(__file__).resolve().parents[1]
NAME = "Skate1-Linux-Ally"
BINARIES = ("skate1", "librexruntime.so", "librexgpu-xenos.so")
LAUNCHER = """#!/bin/sh
set -eu
cd "$(dirname "$0")"
if [ ! -f game/default.xex ] || [ ! -d game/data ]; then
    echo 'Expected game/default.xex and game/data under the folder containing run.sh.' >&2
    exit 1
fi
exec ./skate1 "$@"
"""
INSTRUCTIONS = """Skate 1 for Linux x86-64 with Vulkan

Extract the entire folder onto a writable Linux filesystem. Put your
extracted game folder next to run.sh. Check that it contains default.xex
and the data directory. Launch ./run.sh in desktop mode or add run.sh
to Steam as a non-Steam game. Leave the compatibility tool (Proton) off.
Use the gamepad layout. RB + Start opens Settings. Press Y to quit and A to confirm.

The preset uses fullscreen, 1x, single-pass rendering, stereo and a 30 FPS
cap. Single-pass rendering disables scene MSAA. Settings are in skate1.toml.
Saves and shader storage live under userdata. The first launch can take
longer while the Vulkan driver prepares pipelines. For a fresh install,
extract into a new folder and keep your previous userdata safe.

For timing diagnostics set skate1_frame_stats = true in skate1.toml.
Keep this local build and any shader data with your own copy of the game.
"""


def package(build, archive, sources):
    settings = tomllib.loads((ROOT / "config/skate1.runtime.toml").read_text())
    settings = {key: value for key, value in settings.items() if not key.startswith("d3d12_")}
    settings.update(gpu_backend="vulkan", input_backend="sdl", mnk_mode=False,
                    mnk_mouse=False, fullscreen=True, frame_rate_cap=30, scene_msaa_off=True,
                    audio_force_stereo=True, audio_smooth_credits=True, game_data_root="game",
                    bind_quit="", store_shaders=True, skate1_skip_intro_logos=True)
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp) / NAME
        folder.mkdir()
        for name in BINARIES:
            with (build / name).open("rb") as src:
                ident = src.read(20)
                if ident[:6] != b"\x7fELF\x02\x01" or ident[18:] != b"\x3e\x00":
                    raise ValueError(f"Expected a Linux x86-64 ELF file for {name}")
            shutil.copyfile(build / name, folder / name)
        shutil.copyfile(ROOT / "LICENSE", folder / "LICENSE")
        shutil.copyfile(ROOT / "third_party/rexglue-sdk/LICENSE", folder / "LICENSE-ReXGlue")
        (folder / "portable.txt").touch()
        (folder / "run.sh").write_text(LAUNCHER, encoding="utf-8", newline="\n")
        (folder / "README.txt").write_text(INSTRUCTIONS, encoding="utf-8")
        config = "".join(f"{k} = {json.dumps(v)}\n" for k, v in settings.items())
        (folder / "skate1.toml").write_text(config, encoding="utf-8")
        if sources:
            shaders, pipelines = prepare("vulkan", sources, folder, linux=True)
            print(f"Prepared {shaders} shaders and {pipelines} Vulkan pipelines")

        def permissions(info):
            info.mode = 0o755 if info.isdir() or Path(info.name).name in ("run.sh", "skate1") else 0o644
            return info

        archive.parent.mkdir(parents=True, exist_ok=True)
        with tarfile.open(archive, "x:gz", compresslevel=5) as tar:
            tar.add(folder, arcname=NAME, filter=permissions)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, default=ROOT / "out/build/linux-amd64-release")
    parser.add_argument("--output", type=Path, default=ROOT / "out" / (NAME + ".tar.gz"))
    parser.add_argument("--seed-cache", action="append", type=Path,
                        help="Completed local Vulkan portable run (repeatable)")
    args = parser.parse_args()
    package(args.build, args.output, args.seed_cache)
    print(args.output)
