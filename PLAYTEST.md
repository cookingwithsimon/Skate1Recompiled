# Windows integration test notes

The portable build uses the existing extracted game. Each portable folder has
its own saves under `userdata`. Keep the new DLLs beside the executable. The GPU
plugin and runtime share a new API for photo capture.

## Settings

Edit `skate1.toml` beside the executable with the game closed. The
[default configuration](config/skate1.runtime.toml) lists all the switches.

| Goal | Settings |
|---|---|
| Save replay photos | Keep `skate1_photo_readback = 'auto'` and `readback_resolve_force_length = 0`. The slow `'always'` mode is a fallback for black photos. |
| Reduce GPU work | `scene_msaa_off = true` uses one scene pass and gives up 4× MSAA. Edges may look rougher. |
| Limit the frame rate | `frame_rate_cap = 30` limits guest swaps. Zero disables the cap. |
| Present at 60 on a 120 Hz display | Set `video_mode_refresh_rate = 120.0`, `vsync = true`, `skate1_vsync_half_rate = true` and `frame_rate_cap = 0`. Invalid combinations disable half rate and log a warning. |
| Adjust framing | Try `skate1_field_of_view = 75.0`, `skate1_camera_distance_scale = 1.2` and `skate1_camera_height_offset = 0.15`. |
| Use a wide display | Set `skate1_ultrawide = true`. Leave `skate1_aspect_ratio = 0.0` for automatic detection or set the width divided by height. The HUD stays centred by default. |
| Change effects or startup | Set `skate1_bloom` or `skate1_fisheye` to false. Set `skate1_skip_intro_logos = true` to bypass the two startup clips. |
| Test audio | Try `audio_force_stereo = true` and `audio_smooth_credits = true` separately. Both default to false. |
| Adjust controls | Set `left_stick_deadzone_percentage` or `right_stick_deadzone_percentage` to a fraction such as 0.12. Set `hid_rumble_enabled = false` to disable vibration. |
| Collect diagnostics | Set `audio_stats = true` and `skate1_frame_stats = true`. Record the backend, device, scale, location and steps. Check logs for private paths before sharing. |

## Results on 28 December 2026

The Windows build passed eight timed runs with isolated saves, 1× scaling and
clean shutdown. All runs loaded the requested backend and reported zero unknown
settings and zero old XMA input-offset errors. The last column gives the median
of five-second guest swap rates after dropping the first two windows. Runs
include startup, loading and menus. The routes and settings differ, so these
numbers cannot measure the speedup from any individual change.

| Backend and profile | Seconds | Coverage | Guest swaps/s |
|---|---:|---|---:|
| D3D12 default | 28 | Boot with logos | 60.11 |
| D3D12 default | 38 | Normal build with both startup skips logged | 60.00 |
| D3D12 default | 24 | Packaged binaries with both startup skips asserted | 60.00 |
| D3D12 performance | 130 | Startup and menus | 29.99 |
| D3D12 performance | 115 | Downtown Freeskate, pushing and moving | 29.96 |
| D3D12 wide | 280 | Library Freeskate, pause, replay and photos at 1260×540 | 60.00 |
| Vulkan default | 190 | Career creation, Suburbs training, replay and photo | 59.99 |
| D3D12 120 Hz half rate | 145 | Reload and view three saved photos | 60.00 |

The performance profile combines single-pass rendering, a 30 FPS cap, SDL input,
forced stereo and paced audio. Some five-second gameplay windows had a 95th
percentile frame interval near 46 ms. Display scanout and simulation timing
were not measured independently.

Two D3D12 shots were saved and a third cancelled. Vulkan saved another shot.
All three files had a non-black 175×98 thumbnail and a distinct 640×360 JPEG.
All three reopened in the in-game media player after restart. The readback
override was active for about 53–60 ms per capture. That duration includes the
two-frame wait. It is not a measurement of GPU stall time.

Vulkan Career exercised eight one-packet XMA transitions from offset 16416
to 32. Its first audio window logged 42 silence chunks. Listening tests are
still needed to assess audible dropouts and sync. The 21:9 pause overlay
leaves its outer edges undimmed. MAG challenge covers, physical hotplug and
rumble, Steam Input and macOS remain unverified.

## Repeat the checks

Follow [the build steps](README.md) first, including `python tools/apply_sdk.py`.
The script applies the patch once to the SDK submodule. The patch was also
checked against a clean Git index at `a667bdbd` and reproduced all 25 SDK files.

```bat
devenv.bat cmake --preset win-amd64-relwithdebinfo -DREXGLUE_BUILD_TESTS=ON -DSKATE1_PLAYTEST=OFF
devenv.bat cmake --build out/build/win-amd64-relwithdebinfo --target skate1 unit_tests photo_hooks_test photo_readback_test
third_party\rexglue-sdk\out\win-amd64\unit_tests.exe
third_party\rexglue-sdk\out\win-amd64\photo_hooks_test.exe
out\build\win-amd64-relwithdebinfo\photo_readback_test.exe
python tools/test_extract_iso.py
python tools/smoke.py --seconds 38 --skip-intro
python tools/smoke.py --backend vulkan --seconds 190
```

The suite passed 231 cases and 1,080 assertions. Four existing
`BitStream::Write` cases explicitly skip because of byte order. The standalone
photo hook check, 14 readback tests and three ISO tests also passed.

The smoke runner needs Windows and Python 3.11+. It prints a new run directory
under `work` and saves the initial settings, logs and `report.json`. Use
`--profile wide`, `--profile performance` or `--profile 120hz` to select a preset.
Use `--seed-run PATH` to copy profiles from an earlier portable run.
The smoke test checks startup, telemetry and shutdown. Navigate the game during
the timeout to exercise gameplay. The report's photo counter counts capture
callbacks, including previews that the player later discards.

For scripted input, rebuild with `-DSKATE1_PLAYTEST=ON` and run the smoke
script with `--playtest`. In another terminal use `python tools/test_pad.py PATH start`
or `python tools/test_pad.py PATH snap` with the printed directory. The test
driver requires the marker file in that run. It is excluded from normal builds.
After saving photos, run `python tools/check_photos.py PATH --minimum 3` with
Pillow installed. Lower the minimum for runs with fewer photos.

## Sources

The integration starts at Skate1Recompiled `0cff73c` and carries camera,
presentation and post-processing work from `qol-test` at `2fdf2fc`.
The frame cap and scene hooks derive from
[Kurtisone/Skate1Native](https://github.com/Kurtisone/Skate1Native/tree/1a2437b6).
The [SDK fork](https://github.com/Kurtisone/rexglue-skate3/tree/94cf105a)
provided GPU changes `b77ac7a7`, `d28fa090`, `12d6a2cd` and `281ad87f`,
audio changes `b2f8a02c`, `ebeb3596` and `d1477282`, and input reference
`3cd72439`. Input synchronization also uses the
[Skate 2 patch](https://github.com/christianortel/skate2-recompile-pc/blob/2e53d80a0fd1e2adb2e078386a2e627fa9953fd1/patches/rexglue-0.10.0-input-synchronization.patch)
as a reference. See the project and SDK licences for their respective terms.
