// Game-free Apple Silicon host. Use the same SDL entry point and Xenos loader
// as the game without needing a Metal device on the runner.
#include <cstdio>
#include <memory>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/platform/dynlib.h>
#include <rex/system/gpu_plugin.h>
#include <rex/ui/windowed_app.h>

namespace {
class SmokeApp final : public rex::ui::WindowedApp {
 public:
  explicit SmokeApp(rex::ui::WindowedAppContext& context)
      : WindowedApp(context, "skate1_macos_smoke") {}

  bool OnInitialize() override {
    const auto root = rex::filesystem::GetExecutableFolder() / "vulkan";
    if (!std::filesystem::is_regular_file(root / "share/vulkan/icd.d/MoltenVK_icd.json")) {
      std::fputs("Missing bundled MoltenVK ICD\n", stderr);
      return false;
    }
    rex::platform::DynamicLibrary loader, driver;
    if (!loader.Load(root / "lib/libvulkan.1.dylib") ||
        !loader.GetRawSymbol("vkGetInstanceProcAddr") ||
        !driver.Load(root / "lib/libMoltenVK.dylib") ||
        !driver.GetRawSymbol("vk_icdGetInstanceProcAddr")) {
      std::fputs("Cannot load bundled Vulkan loader or MoltenVK driver\n", stderr);
      return false;
    }
    if (!rex::system::LoadGpuPlugin("xenos", "vulkan")) {
      std::fputs("Cannot create Xenos Vulkan graphics system\n", stderr);
      return false;
    }
    if (rex::cvar::GetFlagByName("vulkan_aa") != "2" ||
        !rex::cvar::Query<bool>("vulkan_parallel_pipeline_creation")) {
      std::fputs("Missing Mac Vulkan AA or parallel pipeline defaults\n", stderr);
      return false;
    }
    app_context().QuitFromUIThread();
    return true;
  }
};

std::unique_ptr<rex::ui::WindowedApp> CreateSmokeApp(rex::ui::WindowedAppContext& context) {
  return std::make_unique<SmokeApp>(context);
}
}  // namespace

REX_DEFINE_APP(skate1_macos_smoke, CreateSmokeApp)
