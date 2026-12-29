// The renderer registers with the dynamically loaded Xenos presenter.
// The SDK retains guest rendering until a native frame is actually supplied.
#include <rex/graphics/native_guest_renderer.h>
#include <rex/system/gpu_plugin.h>

extern "C" REX_GPU_PLUGIN_EXPORT void rex_gpu_set_native_guest_output_renderer(
    rex::graphics::NativeGuestOutputRenderer renderer, void* user_data) {
  rex::graphics::SetNativeGuestOutputRenderer(renderer, user_data);
}
