# Skate1Recompiled

[![Listed on PlayPorted](https://playported.com/badge.svg)](https://playported.com/ports/383-skate/)

An unofficial native PC port of **skate** (EA Black Box, 2007) for Windows, made by
statically recompiling the Xbox 360 executable to C++ with
[ReXGlue](https://github.com/rexglue/rexglue-sdk) v0.10.0, carrying the changes of
[rexglue-skate3](https://github.com/mchughalex/rexglue-skate3), the SDK fork used by
the Skate 3 PC recompilation. Same approach as Skate2Port.

**No game files are included.** You need your own Xbox 360 copy of skate as an ISO.
If you don't own the game, used Xbox 360 discs of skate are common in second-hand
game shops and at flea markets; make the ISO from your own disc.
Everything derived from the game (extracted files, decrypted image, generated C++)
is produced locally and is ignored by git.

Status: boots, intro videos, menus, audio, career start and Freeskate all work.
See [NOTES.md](NOTES.md) for the boot log, fixes and how Skate 1 differs from Skate 2.

## Building

Requirements: Windows, Visual Studio 2022 Build Tools, LLVM/Clang 18+, CMake 3.25+,
Ninja, Python 3. ReXGlue requires Clang.

```bat
git clone --recursive https://github.com/cookingwithsimon/Skate1Recompiled
cd Skate1Recompiled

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

To make the intro movies skippable, create an empty `game/data/AllowMovieSkip.txt`
(the game checks for it; the retail disc doesn't ship it).

To use an SDK checkout elsewhere, configure with `-DREXSDK_DIR=<path>`.

### macOS (Apple Silicon)

The SDK supports macOS on ARM64 through Vulkan on MoltenVK. The game boots and
renders on an M4 Pro (macOS 27, Homebrew LLVM 23), but has seen little play on
a Mac, so expect rendering bugs; reports in the issues are welcome. Intel Macs
are not supported.

Apple Clang (the `clang` from Xcode or the Command Line Tools) is rejected by
the SDK, so the `brew install` below is required: it installs LLVM's own
clang, a different compiler from Apple's. Both live on the same Mac without
conflict. Homebrew installs LLVM "keg-only" in `/opt/homebrew/opt/llvm`, off
your `PATH`, so `clang` in a terminal stays Apple's; the commands below and
the macOS CMake preset call Homebrew's by its full path, so no environment
variables need changing.

```sh
brew install llvm cmake ninja python molten-vk vulkan-loader
git clone https://github.com/cookingwithsimon/Skate1Recompiled
cd Skate1Recompiled
git submodule update --init third_party/rexglue-sdk
cd third_party/rexglue-sdk
for p in $(git config --file .gitmodules --get-regexp '\.path$' | awk '{print $2}'); do
  git submodule update --init --recursive "$p"
done
cd ../..

python3 tools/extract_iso.py "Skate. (USA).iso" game

# Build the rexglue tool from the SDK on its own: the project can't be
# configured until codegen has written generated/rexglue.cmake.
# The linker flags make Homebrew clang link its own libc++ (the system one
# lacks symbols newer headers use); the sysroot stops it from picking up an
# older SDK. The game preset below sets both by itself.
LLVM=/opt/homebrew/opt/llvm
LDFLAGS_BREW="-L$LLVM/lib/c++ -L$LLVM/lib/unwind -lunwind -Wl,-rpath,$LLVM/lib/c++ -Wl,-rpath,$LLVM/lib/unwind"
cmake -S third_party/rexglue-sdk -B out/sdk -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=$LLVM/bin/clang -DCMAKE_CXX_COMPILER=$LLVM/bin/clang++ \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DREXGLUE_ENABLE_TRACY=OFF \
  -DCMAKE_OSX_SYSROOT="$(xcrun --show-sdk-path)" \
  -DCMAKE_EXE_LINKER_FLAGS="$LDFLAGS_BREW" -DCMAKE_SHARED_LINKER_FLAGS="$LDFLAGS_BREW"
cmake --build out/sdk --target rexglue
REXGLUE=third_party/rexglue-sdk/out/mac-arm64/rexglue   # the SDK writes the tool here, not under out/sdk
"$REXGLUE" codegen skate1_manifest.toml   # answer yes if it asks to write generated files

cmake --preset macos-arm64-relwithdebinfo
cmake --build out/build/macos-arm64-relwithdebinfo

# Package it as an app (see below).
tools/make_macos_app.sh --game "$PWD/game"
```

`tools/make_macos_app.sh` builds `out/Skate/Skate.app` with the binary, the
runtime libraries, the GPU plugin and the Vulkan loader/MoltenVK inside, plus
`out/Skate/skate1.toml` beside it. Double-click `Skate.app` to play. Settings
and logs (`logs/`) live in the folder that holds the app, so the whole
`out/Skate` folder can be moved anywhere. Without `--game`, the app looks for
the extracted `game/` folder next to `Skate.app`. Rerunning the script after a
rebuild keeps your `skate1.toml`. To give the app an icon, put your own
`src/skate1.icns` in place (it is not committed). The app links Homebrew's
LLVM runtime, so it runs on Macs that have Homebrew LLVM installed; it is meant
to be built by each player from their own game, not shared.

Without the app, `out/build/macos-arm64-relwithdebinfo/skate1` also runs from
a terminal: copy `config/skate1.runtime.toml` next to it as `skate1.toml` and
put the extracted `game/` folder beside it, or point `game_data_root` at it.
The `d3d12_*` settings are ignored on macOS.

If the build can't find SDK commits, check that `third_party/rexglue-sdk`
points at the fork in `.gitmodules` (`git -C third_party/rexglue-sdk remote -v`);
if it shows upstream `rexglue/rexglue-sdk`, run
`git submodule sync third_party/rexglue-sdk` and update it again.

## SDK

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
| `tools/` | ISO extractor, macOS app packager, codegen/build/run loop, missed-function scanners, screenshot and input scripts |

## Credits

ReXGlue SDK and the Skate 3 recompilation by their authors; this repo only adds
the Skate 1 project, configuration and tools. skate is a trademark of Electronic Arts.

## License

GPL-3.0, see [LICENSE](LICENSE). This covers this repo's own files (project config,
tools, `src/` and `patches/`). The ReXGlue SDK submodule and other third-party code
keep their own licenses. No game files are included or covered.
