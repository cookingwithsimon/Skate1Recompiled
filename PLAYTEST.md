# Integration test notes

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

## Mac frame timing and anti-aliasing

1. Reapply the SDK patches and rebuild the game and GPU plugin together.
   Keep your save and cache. Set 720p, a 30 FPS cap, High AA and
   `skate1_frame_stats = true`. Leave `async_shader_compilation = false`.
   Check the log for `Vulkan edge AA active (level 2)`.
2. Open skater selection, then skate the same Downtown route for at least
   five minutes. Repeat after restarting. Keep the two logs separate so
   first-use costs are visible. On the second launch, look for
   `Created ... graphics pipelines from Vulkan storage` with a nonzero count.
   Check the longest `Skate 1 selection` frame,
   then find any `Skate 1 long frame` lines over 100 ms. Compare
   `previous_swap_ms` with nearby `First use of` pipeline timings.
3. To isolate a regression, repeat with `vulkan_parallel_pipeline_creation = false`.
   Keep the other settings unchanged. Compare the same route and cache state.
4. In a fixed view of a rail, switch between Off, Low and High. Inspect
   diagonal edges, thin lines, lettering and shadow detail. Keep 4x MSAA
   disabled for the frame timing comparison.

In a Windows Vulkan stress test, a temporary test plugin added 40 ms
to each pipeline compilation. With an empty game cache, serial compilation
produced a 651 ms selection frame and a 1,022 ms gameplay frame. Parallel
compilation reduced these peaks to 46 ms and 126 ms. A separate run with
the regular plugin restored all 104 requested pipelines from storage.
These results test scheduling and cache reuse. Apple Silicon timings are
still needed.

## Native resolution changes on Windows and Linux

Select Native in Graphics and restart. In Downtown, open Settings with F1
or RB + Start. Apply 720p, 1080p, 1440p, 4K and 720p in sequence. Check
the `native guest output` dimensions after each change. The HUD corners
should stay visible and the camera should keep the same framing. Restart
with 4K selected and confirm the first native frame is 3840x2160.
Collect timings separately from frame captures, which can stall the game
while copying a full-resolution image.

## Sidekick name entry

Use a fresh portable run with `audio_stats = true`. For a silent test build
with `REXGLUE_BUILD_TESTS=ON` to include SDL's dummy audio driver, then set
`SDL_AUDIO_DRIVER=dummy` in the test process environment. Leave `audio_mute`
off so the counters measure the game mix.

1. From Skater Select choose Create Skater. Move down twice and right once
   from 1, then press A to enter S.
2. Leave the pad untouched for two complete five-second audio windows.
3. Move right and select D, then press X to remove it. Check that the field
   returns to S. Wait another two complete windows.

On Windows D3D12, the original build produced continuous audio while idle.
After mapping disconnected chatpad polls to an empty queue, all four idle
windows had zero active chunks and zero inserted silence. Selecting D and
deleting it produced 53 and 34 active chunks in their respective windows.

## Loading and portable shader storage

At 30 FPS the render thread now does part of its wait before it takes the
lock shared with the main loop. It allows 6 ms on Linux and one 60 Hz
refresh on Windows for rendering, then corrects the remaining timing
error in Swap. The previous limiter held this lock throughout the wait.
Under Linux software Vulkan, the title screen kept
animating for 168 seconds without reaching Start. Both revised Linux
playtests reached Downtown and accepted the test pad's push command.
The Linux checks used WSL2, Wayland and Mesa llvmpipe. Software rendering
ran at roughly 1–3 FPS in the city. The Ally still needs a hardware test.
The release archive loaded all 212 prepared Vulkan pipelines. The 64-second
launch recorded active stereo audio with zero inserted silence. The process
exited with code 0 after SIGTERM. The SDK logged callback delivery warnings
during teardown. A separate run under concurrent build load had 75 ms of
inserted silence in its first window and none later.

### Downtown comparison before the skater selection fix

Two 120-second Windows D3D12 playtests used identical executables, DLLs,
initial settings, disposable save and button sequence. Both selected
Downtown Freeskate and pushed at 103 seconds. Only the prepared run started
with local ReXGlue storage. It rebuilt 179 pipelines in 983 ms at launch.

| Measurement | Empty storage | Prepared storage |
|---|---:|---:|
| Longest interval entering Downtown (65–110 s) | 476.09 ms | 76.51 ms |
| Intervals at least 100 ms entering Downtown | 5 | 0 |
| Worst five-second p95 after startup | 40.51 ms | 33.85 ms |
| Longest interval across the whole run | 476.09 ms | 126.22 ms |

The prepared run met the 36 ms p95 and 150 ms maximum limits. It averaged
29.96 swaps per second after warmup. Skater selection still produced a
126.22 ms pause. The empty-cache control failed both timing limits. Neither
run inserted audio silence. These measurements cover guest swaps on this
PC. New scenes or driver changes can still incur compilation costs.

An empty shader cache can still stall on first use. To reuse work from
completed local portable runs, close the game, then merge matching 1x runs
into a fresh folder. Keep the resulting files private with your game.

```sh
python tools/prepare_cache.py d3d12 work/seed work/run1 work/run2
python tools/prepare_cache.py vulkan work/seed work/run3 work/run4
python tools/smoke.py --profile performance --seed-cache work/seed --seconds 120 --max-p95-ms 36
```

Each command reads shader and pipeline records for one backend. It refuses
to replace an existing pair. On Linux the Vulkan conversion needs
`libxxhash.so.0`. Windows and Linux write the same version tag with different
bitfield padding. The converter verifies the record hashes and recalculates
them for Linux. A hardware driver can still need to compile the descriptions.

Use the prepared folder on the same platform that created it. Run the
converter on Linux before testing Vulkan records collected on Windows.
Use `--seed-run` separately to copy the test profile. Omit `--seed-cache` for
a cold run. The optional `--max-frame-ms` checks the recorded maximum across
startup and play. Each interval of at least 50 ms also logs the previous swap,
limiter wait and remaining time. Avoid screenshots during timing comparisons.

### Skater selection on 29 December 2026

The first skater frame needs to read back luminance for bloom. The graphics
thread used to compile render-target transfer and dump pipelines while the
render thread waited for that readback. The D3D12 and Vulkan backends now
prepare the menu combinations when they initialize Skate's shader storage.
This moves some driver work to startup. Bloom, the readback fence and the
normal memory allocation settings are unchanged.

The achievement overlay also requested continuous redraws with an empty
queue. On this Windows PC, Vulkan presented the same image up to six times
per guest frame. With the queue empty it now presents at the game's cadence.
Incoming notifications request an immediate UI paint and keep animating
until the queue is empty.

Run one game instance at a time. With a disposable save and prepared local
cache, open Skater Select from the title screen in a test build. This command
enables the timing checks.

```sh
python tools/smoke.py --profile performance --backend d3d12 --playtest --skip-intro --seconds 65 --seed-run work/save --seed-cache work/seed --max-selection-ms 50 --max-p95-ms 36
```

Use the folders from your own runs. In a second terminal, send
`python tools/test_pad.py PATH start` once the title is ready. The Windows
tests pressed Start at 46 and 49 seconds, then Down and A at 52 seconds.
The gate measures 30 consecutive guest swap intervals beginning with the
interval containing player one's transition from title presence to skater
selection. A missing or incomplete sample fails the gate. A full-run limit
such as `--max-frame-ms 100` checks other loading pauses separately.

| Backend | Selection maximum | Longest interval across run | Worst five-second p95 after startup |
|---|---:|---:|---:|
| D3D12, 118 seconds | 33.47 ms | 77.60 ms | 33.60 ms |
| Vulkan, 63 seconds | 33.50 ms | 36.76 ms | 33.51 ms |

Both tests used the 30 FPS performance profile on a Windows RTX 4070.
The D3D12 run continued into Downtown Freeskate and averaged 29.99 guest
swaps per second after startup. With 4× scene MSAA retained, a separate
D3D12 test measured 40.20 ms at selection, down from 137.45 ms before
the warmup. A simultaneous launch of another game instance disrupted
whole-run timing in earlier tests of both backends.

The Linux playtest reached the saved-skater list with 212 Vulkan pipelines.
WSL2 used Mesa llvmpipe and sustained roughly 9 FPS in the 3D menu. Its
30-frame selection maximum was 123.39 ms. This verifies navigation only.
The Ally still needs a hardware timing pass.

### Downtown load after the small-block allocator change

The 77.60 ms guest frame in the previous D3D12 run occurred during city
setup. A separate trace showed the GPU command processor idle while the
render thread repeatedly waited on the small-block pool. Loading and
rendering were handing the lock back and forth through kernel events.

The pool constructor now sets the guest critical section's spin count to
256. This gives a thread a brief chance to acquire the lock when the other
thread is about to release it. The original blocking wait still runs if it
remains busy. Other locks and the 30 FPS limiter are unchanged.

To repeat the check, build with `SKATE1_PLAYTEST=ON`. Supply a disposable
save with a skater in the first saved slot and a prepared cache for the
chosen backend. Run one instance at a time. The test opens the saved skater,
chooses Downtown Freeskate and sends three pushes.

```sh
python tools/downtown.py --backend d3d12 --seed-run work/save --seed-cache work/seed
python tools/downtown.py --backend vulkan --seed-run work/save --seed-cache work/seed
```

The 118-second run writes `downtown.json` alongside the smoke report.
Use `python tools/downtown.py --check PATH` to recheck a completed run.
The test requires the Downtown audio file probe and player-one Freeskate
presence between 66 and 110 seconds. The two messages can arrive in
either order. The check also requires continuous swap reports and fails
on any guest interval of at least 50 ms logged in that period. The reported
maximum includes the entire five-second windows at both edges, so it can
also include a nearby interval outside the gate.

On the Windows RTX 4070 with the prepared cache, the original D3D12
log failed this check with one 77.60 ms interval at 70.713 seconds.
The same save and route passed on both backends after the change.

| Windows test | Maximum across covering windows | Intervals at least 50 ms in the gate | Skater selection maximum |
|---|---:|---:|---:|
| D3D12 | 34.08 ms | 0 | 33.50 ms |
| D3D12 repeat | 33.95 ms | 0 | 33.55 ms |
| Vulkan | 34.40 ms | 0 | 33.63 ms |

All three runs averaged 30 guest swaps per second after startup and had
no inserted audio silence. The two D3D12 runs still had one interval over
50 ms each during startup, before the Downtown check.

The Linux x86-64 playtest reached Downtown Freeskate with the same
allocator change. The WSL2 software renderer required a longer run, with
player-one Freeskate at 132 seconds. A guest frame showed the skater in
Downtown. This was a navigation check under concurrent build load. The
50 ms hardware timing gate still needs an Ally run.

## Native Linux handheld build

With the patched SDK, code generation and extracted game in place, run
these commands on x86-64 Linux with Clang 20, Ninja and Python 3.11 or later.

```sh
cmake --preset linux-amd64-release -DSKATE1_PLAYTEST=OFF
cmake --build --preset linux-amd64-release --target skate1
python3 tools/package_ally.py --seed-cache work/run3
```

Omit the seed option to package without shaders. The archive in `out` has
the runtime, Vulkan plugin, settings and launcher. Extract it on a writable
Linux filesystem. Place your extracted `game` directory beside `run.sh`.
Launch `./run.sh` or add it to Steam with Proton disabled. Use a gamepad
layout. RB + Start opens Settings. Y opens quit confirmation. The preset uses fullscreen,
1x single-pass rendering, 30 FPS, stereo, SDL input and startup logo skips.

## Earlier frame pacing tests on 29 December 2026

The 30 FPS performance profile now uses a high-resolution waitable timer on
Windows where available. Small wake-up delays keep the original schedule.
A delay of at least a quarter frame starts a fresh interval to prevent a
burst of short frames. The default cap stays at zero.

Each comparison used two 50-second launches with identical settings for that
backend and fresh portable folders. The runner excluded two startup windows.
Each row reports the median of seven five-second window percentiles during
startup and menus. Both builds averaged 30.00 guest swaps per second on each
backend. These measurements do not include monitor scanout.

| Backend | Previous p95 | Updated p95 | Previous p99 | Updated p99 |
|---|---:|---:|---:|---:|
| D3D12 | 46.07 ms | 33.50 ms | 46.92 ms | 33.67 ms |
| Vulkan | 34.49 ms | 33.50 ms | 34.74 ms | 33.73 ms |

A separate 165-second D3D12 performance run covered Downtown Freeskate,
pushing, pausing, replay and resuming play. All 30 measured windows met the
36 ms p95 limit. The worst p95 was 33.98 ms and the run averaged 29.76 FPS
after warmup. The worst p99 reached 245.01 ms during the transition into
Downtown. The limiter cannot eliminate loading stalls. The audio diagnostic
reported zero inserted silence.

To repeat this test, use the following command with either backend.

```bat
python tools/smoke.py --backend d3d12 --profile performance --skip-intro --seconds 50 --max-p95-ms 36
```

The optional threshold checks the **worst** five-second p95 after warmup.
The 36 ms example allows some scheduling variation above the 33.33 ms target.
Use `--frame-cap 30` with the default profile to test the limiter independently
of the other performance settings. The report includes raw swap windows, the
average rate over measured time, median window values and worst p95 and p99.

## Follow-up checks on 28 December 2026

The full Windows suite passed 242 cases and 2,561 assertions with zero skips.
Four previously skipped bitstream cases now run. The writer preserves adjoining
bits and uses the same byte order as the reader. The new tests check every
starting bit position and every field width from 0 through 57 against an
independent bit-by-bit reference. The photo hooks, 14 readback tests and three
ISO tests also passed, along with four checks for the diagnostic tools.

| Area | Result |
|---|---|
| 21:9 pause screen | The pause menu stayed centred. In Downtown Freeskate the left and right outer 11% of the image dimmed by 73% and 68% on D3D12, and 74% and 69% on Vulkan. These are mean luminance changes from paired frames. |
| Magazine covers | The test pad called the game's magazine photo request in an isolated profile. Both backends produced a 640×360 JPEG with luminance spanning 0–255 and restored readback. This exercises the encoder and album slot. Full challenge progression and subsequent cover reload remain untested. |
| Audio | The worker now wakes without an additional 500 ms sleep and SDL waits for the first guest frame. On the 124-second D3D12 and 150-second Vulkan runs, the mix was active and the 53 complete reporting windows recorded zero inserted silence and zero full-scale samples. Speaker quality and audiovisual sync still need listening tests. |
| Input | 17 tests passed. Ten repeated SDL virtual controller runs covered removal during rumble and reconnection. A real XInput controller returned 20 successful state reads. Hardware unplugging, motor response and Steam Input remain unverified. |
| macOS | Local checks covered configuration generation, preserving edits, C++ syntax, CI YAML and staging commands. The new Apple Silicon CI host checks the loader, MoltenVK and Xenos without retail files. Native compilation, CI execution and gameplay are still pending. |

The first two wide test reports flagged a missing EA HD bumper. At 1260×540
the SDK reports a standard-definition mode and the game requests only the
second logo. The runner now checks the exact list for the chosen resolution.
The final portable build passed 26-second startup and shutdown checks in
Vulkan wide and D3D12 default modes. Both runs logged the expected logo skips,
an active mix and zero inserted silence with both test build options disabled.

## Initial integration baseline on 28 December 2026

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
to 32. Before the audio startup fix its first audio window logged 42 silence
chunks, or 224 ms.

## Repeat the checks

Follow [the build steps](README.md) first, including `python tools/apply_sdk.py`.
The script applies the patch once to the SDK submodule. The patch was also
checked against a clean Git index at `a667bdbd` and reproduced all 35 SDK files.

```bat
devenv.bat cmake --preset win-amd64-relwithdebinfo -DREXGLUE_BUILD_TESTS=ON -DSKATE1_PLAYTEST=OFF
devenv.bat cmake --build out/build/win-amd64-relwithdebinfo --target skate1 unit_tests photo_hooks_test photo_readback_test
third_party\rexglue-sdk\out\win-amd64\unit_tests.exe
third_party\rexglue-sdk\out\win-amd64\photo_hooks_test.exe
out\build\win-amd64-relwithdebinfo\photo_readback_test.exe
python tools/test_extract_iso.py
python tools/test_smoke.py
python tools/smoke.py --seconds 38 --skip-intro
python tools/smoke.py --backend vulkan --seconds 190
```

The smoke runner needs Windows or Linux and Python 3.11+. It prints a new run directory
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

In Freeskate with a disposable profile and an empty first album slot, run
`python tools/test_pad.py PATH cover`, then `python tools/check_photos.py PATH --cover`.
This writes a test cover into the guest album and checks the resulting JPEG.
After a timed run use `python tools/audio_check.py PATH` to verify signal levels
and silence counters. The diagnostic uses aggregate values before SDL device
conversion and saves no audio.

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
