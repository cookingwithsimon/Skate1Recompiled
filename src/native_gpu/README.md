# Native Vulkan renderer (experimental)

This optional build integrates [Kurtisone's Skate1Native 0.3.6](https://github.com/Kurtisone/Skate1Native/tree/1a2437b68b86e5b7e9830c61e5b642192d02783a)
on Windows x64 and Linux x64. See its [third-party credits](https://github.com/Kurtisone/Skate1Native/blob/1a2437b68b86e5b7e9830c61e5b642192d02783a/THIRD_PARTY.md)
for Plume, XenosRecomp and the other components. The compatibility patches
apply to build-local copies of that version. The external source stays intact.

## Build

1. Follow the normal project build instructions through code generation.
   For an existing build, rerun `python tools/apply_sdk.py` to add the
   display gamma hook and rebuild the GPU plugin along with the executable.
2. In a separate folder clone `https://github.com/Kurtisone/Skate1Native.git`
   at commit `1a2437b68b86e5b7e9830c61e5b642192d02783a`.
   Follow its Linux build instructions to generate `out/native/shader_cache.cpp`
   from your own copy of the game. For Windows, the Linux or WSL generated
   cache works. Keep both the cache and the resulting executables local.
3. Pass the two paths as absolute paths. For example, in the Linux build
   environment with the external checkout mounted at `/native` run

   ```sh
   cmake --preset linux-amd64-release -DSKATE1_NATIVE_GPU=ON -DSKATE1_NATIVE_SOURCE=/native -DSKATE1_SHADER_CACHE=/native/out/native/shader_cache.cpp
   cmake --build --preset linux-amd64-release --target skate1
   ```

   On Windows use the `win-amd64-relwithdebinfo` preset with Windows paths.
   Use the GPU plugin and runtime built alongside the executable. Reconfigure
   with `-DSKATE1_NATIVE_GPU=OFF` to build without these dependencies.

## Test

Open Settings with F1 or RB + Start. Select **Graphics → Renderer → Native (beta)**.
Apply and restart. This automatically disables scene MSAA.
The log should show the Plume device followed by `native_gpu: presenting native frames`.
After restart, Graphics shows native edge smoothing (Off, Low, High)
and brightness (70–110%). Both apply immediately. The final Vulkan pass
smooths corners before applying the game's display gamma table. At 100%,
brightness adds no adjustment to that table. The pass also affects the HUD.
Use Low or Off if you prefer sharper text.

The compiled presentation shader is included. After editing `pack.hlsl`,
run `python3 tools/pack_shader.py --dxc /path/to/dxc-linux` with a SPIR-V
build of DXC and rebuild. No changes to the title shader cache are needed.

Select Xenos and restart to return to the standard renderer. If startup fails,
set `native_gpu`, `native_gpu_render` and `native_gpu_present` to `false` in
`skate1.toml` with the game closed.

The title's D3D hooks record draws for the native Vulkan renderer. The SDK
still handles presentation, guest command processing and fallback passes.
On Windows the graphics API setting selects the SDK backend. Native draws
use Vulkan even with the D3D12 presenter. The plugin exports the callback
registration entry point. The native scene uses 16:9. Change **Display →
Render resolution** while running, or set `native_gpu_render_scale` to
100, 150, 200 or 300 for 720p, 1080p, 1440p or 2160p. Keep the SDK scales
at 1. The game still reports a 720p video mode. The renderer scales scene
targets, viewports and resolves, then hands the full frame to the presenter.
Small effects and source assets retain their original detail. Look for
`native_gpu: native guest output 3840x2160` when checking 4K.
Ultrawide, replay photos and color matching need separate validation on
the native path. Use Xenos for those features.

For regression testing, run through the logos, select an existing skater and
enter Downtown Freeskate. Stay in game for at least 1,000 frames. The original
Windows integration failed around 512 frames because every upload buffer
mapping incremented an 8-bit reference count. The upload patch balances
mappings on initialization, overflow and frame submission. It also bypasses
draw capture when the renderer is disabled.
