// The renderer registers with the dynamically loaded Xenos presenter.
// The SDK retains guest rendering until a native frame is actually supplied.
#include <rex/graphics/native_guest_renderer.h>
#include <rex/system/gpu_plugin.h>
#include <array>
#include <cstring>
#include <mutex>

namespace {
std::mutex gamma_mutex;
std::array<uint32_t, 256> gamma_table;
bool have_gamma = false;
}  // namespace

namespace rex::graphics {
// Snapshot the complete guest LUT on the command thread, before either
// backend hands presentation off to the native Vulkan renderer.
void PublishNativeGamma(const void* table) {
  if (!HasNativeGuestOutputRenderer()) return;
  std::lock_guard lock(gamma_mutex);
  std::memcpy(gamma_table.data(), table, sizeof(gamma_table));
  have_gamma = true;
}
}  // namespace rex::graphics

extern "C" REX_GPU_PLUGIN_EXPORT void rex_gpu_set_native_guest_output_size(
    uint32_t width, uint32_t height) {
  rex::graphics::SetNativeGuestOutputSize(width, height);
}

extern "C" REX_GPU_PLUGIN_EXPORT bool rex_gpu_get_native_gamma_ramp(uint32_t* entries) {
  std::lock_guard lock(gamma_mutex);
  if (!have_gamma || !entries) return false;
  std::memcpy(entries, gamma_table.data(), sizeof(gamma_table));
  return true;
}

extern "C" REX_GPU_PLUGIN_EXPORT void rex_gpu_set_native_guest_output_renderer(
    rex::graphics::NativeGuestOutputRenderer renderer, void* user_data) {
  rex::graphics::SetNativeGuestOutputRenderer(renderer, user_data);
}
