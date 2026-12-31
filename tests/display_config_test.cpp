#include <chrono>
#include <iostream>

#include "skate1_display_config.h"

int main() {
  using skate1::display::Save;
  namespace fs = std::filesystem;
  auto path =
      fs::temp_directory_path() /
      ("skate1-display-" +
       std::to_string(
           std::chrono::steady_clock::now().time_since_epoch().count()) +
       ".toml");
  struct Cleanup {
    fs::path path;
    ~Cleanup() {
      std::error_code ec;
      fs::remove(path, ec);
    }
  } cleanup{path};
  const auto read = [&] {
    std::ifstream file(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), {});
  };
  try {
    Save(path, {{"fullscreen", "true"}});
    if (!toml::parse(read())["fullscreen"].value_or(false)) return 1;

    const std::string prefix = "\xEF\xBB\xBF";
    const std::string bindings = "[controller]\r\nname = 'Test #2'\r\n";
    std::ofstream(path, std::ios::binary)
        << prefix << "  fullscreen = true # keep\r\n"
        << bindings;
    Save(path, {{"fullscreen", "false"}, {"frame_rate_cap", "60"}});
    if (read() != prefix +
                      "frame_rate_cap = 60\r\n  fullscreen = false # keep\r\n" +
                      bindings)
      return 2;

    Save(path, {{"native_aa", "0"}, {"native_brightness", "90"}});
    const auto graphics = toml::parse(read());
    if (graphics["native_aa"].value_or(-1) != 0 ||
        graphics["native_brightness"].value_or(-1) != 90 ||
        graphics["frame_rate_cap"].value_or(-1) != 60 ||
        !read().ends_with(bindings)) return 6;

    skate1::display::Changes updates;
    skate1::display::NativeResolution(updates, "300");
    Save(path, updates);
    const auto scaled = toml::parse(read());
    if (scaled["native_gpu_render_scale"].value_or(0) != 300 ||
        scaled["draw_resolution_scale_x"].value_or(0) != 1 ||
        scaled["draw_resolution_scale_y"].value_or(0) != 1 ||
        scaled["resolution_scale"].value_or(0) != 1 ||
        !scaled["scene_msaa_off"].value_or(false)) return 7;
    for (auto level : {"msaa", "0", "1", "2"}) {
      updates.clear();
      skate1::display::VulkanAntiAliasing(updates, level);
      Save(path, updates);
      const auto mac = toml::parse(read());
      const bool msaa = std::string(level) == "msaa";
      if (mac["vulkan_aa"].value_or(-1) != (msaa ? 0 : std::stoi(level)) ||
          mac["scene_msaa_off"].value_or(msaa) == msaa || !read().ends_with(bindings)) return 8;
    }

    const std::string invalid = "fullscreen = true\nbad = [\n";
    std::ofstream(path, std::ios::binary) << invalid;
    try {
      Save(path, {{"fullscreen", "false"}});
      return 3;
    } catch (const toml::parse_error&) {
      if (read() != invalid) return 4;
    }
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 5;
  }
  return 0;
}
