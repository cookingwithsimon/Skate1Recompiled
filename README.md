# Skate1Recompiled

[![Listed on PlayPorted](https://playported.com/badge.svg)](https://playported.com/ports/383-skate/)

An unofficial native PC port of **skate** (EA Black Box, 2007) for Windows, made by
statically recompiling the Xbox 360 executable to C++ with
[ReXGlue](https://github.com/rexglue/rexglue-sdk) v0.10.0, carrying the changes of
[rexglue-skate3](https://github.com/mchughalex/rexglue-skate3), the SDK fork used by
the Skate 3 PC recompilation. Same approach as Skate2Port.

**No game files are included.** You need your own Xbox 360 copy of skate as an ISO.
Everything derived from the game (extracted files, decrypted image, generated C++)
is produced locally and is ignored by git.

Status: boots, intro videos, menus, audio, career start and Freeskate all work.
See [NOTES.md](NOTES.md) for the boot log, fixes and how Skate 1 differs from Skate 2.
See [PLAYTEST.md](PLAYTEST.md) for the integration settings, test commands and results.

## Building

Requirements: Windows, Visual Studio 2022 Build Tools, LLVM/Clang 18+, CMake 3.25+,
Ninja, Python 3. ReXGlue requires Clang.

```bat
git clone --recursive https://github.com/cookingwithsimon/Skate1Recompiled
cd Skate1Recompiled
python tools\apply_sdk.py

rem 1. Extract your own ISO into game/
powershell -ExecutionPolicy Bypass -File tools\extract_iso.ps1 -Iso "Skate. (USA).iso" -Out game

rem 2. Configure (builds the SDK as part of the project)
devenv.bat cmake --preset win-amd64-relwithdebinfo

rem 3. Build the rexglue tool, then recompile the game (about 9 minutes)
devenv.bat cmake --build out/build/win-amd64-relwithdebinfo --target rexglue
third_party\rexglue-sdk\out\win-amd64\rexgluerd.exe codegen skate1_manifest.toml

rem 4. Reconfigure so CMake sees the generated sources, then build
devenv.bat cmake --preset win-amd64-relwithdebinfo
devenv.bat cmake --build out/build/win-amd64-relwithdebinfo
```

Copy `config/skate1.runtime.toml` next to `skate1.exe` as `skate1.toml`. It
holds the settings Skate 1 needs (GPU plugin, vsync, depth conversion, memory
coherency). Since SDK 0.10 the GPU emulation is a separate library,
`rexgpu-xenos`, copied next to the exe by the build and selected by
`gpu_plugin = 'xenos'`; without that line the game starts with no GPU.
After the first build, codegen reruns on its own whenever its inputs change.
`game_data_root` may be relative to the exe. A `portable.txt` beside the exe keeps
saves in a `userdata` folder there.

Set `skate1_skip_intro_logos = true` to skip both startup logos. The attract
movie and story videos still play.

### In-game settings

Press **F1** or **RB + Start** to open Settings. Use the mouse or arrow keys
to change a row. **Tab** switches between Display and Graphics. On a controller
use the D-pad or left stick and switch tabs with either bumper.

- **Enter / A** applies and saves changes to the active `skate1.toml`.
- **Esc / B** closes the menu and discards unapplied changes.
- **Q / Y** opens quit confirmation. Outside Settings, Esc keeps its usual quit action.

Display includes fullscreen, render resolution, frame limit, VSync, FPS counter
and, on Windows, graphics API. Graphics includes MSAA, texture filtering,
bloom, fisheye and field of view. A star marks edits. Restart when prompted.
The overlay captures game controls. The simulation continues underneath,
so open the game's pause screen first if needed.

Builds with the [experimental native renderer](src/native_gpu/README.md)
also have a Renderer row in Graphics. Select **Native (beta)** on Windows
or Linux, apply and restart. The switch carries over the selected resolution
and turns off scene MSAA. In Native mode the Graphics page offers
edge smoothing (Off, Low or High) and a brightness adjustment. The
default 100% uses the game's display gamma. Both settings apply live.

The game uses its original 30 FPS cadence in the main, pause and backpack
menus to reduce selection delay at higher frame rates. Your selected frame
limit resumes when the skating camera updates again. A custom limit below
30 FPS still takes precedence.

### Higher resolutions

The default is the original 1280x720. Use **Display → Render resolution**
to switch live in Native mode. Xenos resolution changes require a restart.
You can also close the game and run the Python 3.11+ tool against the
`skate1.toml` beside the executable.

```bat
python tools\resolution.py 1440p path\to\skate1.toml
python tools\resolution.py 4k path\to\skate1.toml
python tools\resolution.py 720p path\to\skate1.toml
```

| Preset | Render scale | Default display |
|---|---|---|
| `720p` | 1x, 1280x720 | 1280x720 window |
| `1080p` (Native only) | 1.5x, 1920x1080 | borderless fullscreen |
| `1440p` | 2x, 2560x1440 | borderless fullscreen |
| `4k` | 3x, 3840x2160 | borderless fullscreen |

Xenos renders at whole multiples of 720p. On a 1080p screen, `1440p`
is scaled down to fit. Fullscreen uses the desktop
resolution, and a preset above it gives smoother edges at a higher GPU cost.

Add `--display window` for a 1280x720 window, `--display 1920x1080` for another
window size or `--display keep` to change only the render scale. Window sizes are
multiplied by the Windows display scale and are also reported to the game as its
video mode, so fullscreen is the safer choice. `--dry-run` shows the changes
without saving. The tool leaves saves and other settings alone.

The SDK's `resolution` setting changes the reported video mode and window, not
the render scale. D3D12 pipeline caches are separate for each scale, so expect
some stutter the first time you use one. Scaling on Vulkan is experimental.

To use an SDK checkout elsewhere, apply the same patch there before configuring
with `-DREXSDK_DIR=<path>`.

### macOS (Apple Silicon)

The Mac port uses Vulkan through MoltenVK on ARM64. The SDK accepts Apple
Clang 16 or later. The presets below use Homebrew LLVM.

For an M4 Pro, start with 720p and a 30 FPS limit. Fresh Mac installs use
**Graphics → Anti-aliasing → High**. Low and High smooth edges during
presentation while keeping the scene single-sampled. Selecting 4x MSAA
instead replays the scene in three bands and can be much slower.
Existing configs are preserved. To enable High manually, set
`scene_msaa_off = true` and `vulkan_aa = 2` (Low is 1, Off is 0).
If you previously set `swap_post_effect` to FXAA, choose `'none'` and restart.
With High active, the log contains `Vulkan edge AA active (level 2)`.
On Mac, new Vulkan pipelines can compile in parallel before each submission.
See the [Mac test steps](PLAYTEST.md#mac-frame-timing-and-anti-aliasing)
for timing comparisons and the switch to disable parallel compilation.

```sh
brew install llvm cmake ninja python
git clone https://github.com/cookingwithsimon/Skate1Recompiled
cd Skate1Recompiled
git submodule update --init third_party/rexglue-sdk
python3 tools/apply_sdk.py
cd third_party/rexglue-sdk
for p in $(git config --file .gitmodules --get-regexp '\.path$' | awk '{print $2}'); do
  git submodule update --init --recursive "$p"
done
cd ../..

python3 tools/extract_iso.py "Skate. (USA).iso" game

# The first configure builds just the SDK and code generator.
cmake --preset macos-arm64-release
cmake --build --preset macos-arm64-release --target rexglue
REXGLUE=third_party/rexglue-sdk/out/mac-arm64/rexglue   # the SDK writes the tool here, not under out/sdk
"$REXGLUE" codegen skate1_manifest.toml   # answer yes if it asks to write generated files

cmake --preset macos-arm64-release
cmake --build --preset macos-arm64-release --target skate1
```

The build stages the Vulkan loader, MoltenVK and its ICD under `vulkan/` beside
the executable. A fresh build creates `skate1.toml` without Windows-only
`d3d12_*` settings and preserves later edits. Put `game/` beside the executable
or set `game_data_root` to its absolute path.

## SDK

The integration branch keeps the submodule at `a667bdbd`. The setup command
applies [the SDK patches](patches/) locally. Git will
report a modified submodule after setup. Running the command again is safe.

`third_party/rexglue-sdk` is upstream rexglue-sdk v0.10.0 with the rexglue-skate3
fork (102 commits on v0.8.0) merged on top, plus the fixes this port needs, which
used to be `patches/rexglue-sdk.patch`:

- **codegen: vpkuwus/vpkuhus aliasing.** When the destination register equals a
  source (`vpkuwus v0,v12,v0`), the generated code overwrote its input mid-way.
  Skate 1's VP6 video decoder always uses that form, causing green block
  corruption in every video. Still present upstream in v0.10.0.
- **readback_resolve_force_length**: always reads back one exact resolve length
  (the Skate 1 photo target).
- **Guest backtrace** on calls to unregistered functions (finding missed functions).
- **imgui**: works with stock imgui (v1.92.5, the upstream pin; the fork's pinned
  commit is not fetchable), and the overlay draw loop uses `CmdLists.Size`.

The GPU page-state flicker fix and the Win32 Alt-key fix are gone: v0.10.0 fixes
the first itself and replaced the Win32 window with SDL. The presets build with
`REXGLUE_ENABLE_PERF_COUNTERS=OFF` (about 6% CPU saved on the GPU thread).

Linux builds of SDL need the X11 development headers, including libXi
(XInput2), plus an audio backend (ALSA, PulseAudio or PipeWire).

## Layout

| Path | What |
|---|---|
| `skate1_manifest.toml` | ReXGlue project manifest |
| `config/skate1_functions.toml` | setjmp/longjmp and function boundary overrides |
| `config/skate1.runtime.toml` | runtime settings to copy next to the exe |
| `src/` | app shell (portable path handling) |
| `tools/` | ISO extractor, codegen/build/run loop, missed-function scanners, screenshot and input scripts |

## Credits

ReXGlue SDK and the Skate 3 recompilation by their authors; this repo only adds
the Skate 1 project, configuration and tools. skate is a trademark of Electronic Arts.

## License

GPL-3.0, see [LICENSE](LICENSE). This covers this repo's own files (project config,
tools, `src/` and `patches/`). The ReXGlue SDK submodule and other third-party code
keep their own licenses. No game files are included or covered.
