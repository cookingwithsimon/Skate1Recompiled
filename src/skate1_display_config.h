#pragma once

#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <toml++/toml.hpp>

namespace skate1::display {
using Changes = std::map<std::string, std::string>;

// The native renderer scales its own surfaces. Scaling Xenos as well would
// allocate a second set of enlarged render targets for the fallback path.
inline void NativeResolution(Changes& changes, const std::string& percent) {
  changes["native_gpu_render_scale"] = percent;
  changes["draw_resolution_scale_x"] = changes["draw_resolution_scale_y"] =
      changes["resolution_scale"] = "1";
  changes["scene_msaa_off"] = "true";
}

inline void VulkanAntiAliasing(Changes& changes, const std::string& choice) {
  const bool msaa = choice == "msaa";
  changes["scene_msaa_off"] = msaa ? "false" : "true";
  changes["vulkan_aa"] = msaa ? "0" : choice;
}

// Only replace top-level values. Verify the entire document before replacing
// the file so unusual TOML, comments, controller bindings and paths survive.
inline void Save(const std::filesystem::path& path, const Changes& changes) {
  namespace fs = std::filesystem;
  std::string original;
  if (fs::exists(path)) {
    std::ifstream in(path, std::ios::binary);
    in.exceptions(std::ios::failbit | std::ios::badbit);
    original.assign(std::istreambuf_iterator<char>(in), {});
  }
  const bool bom = original.starts_with("\xEF\xBB\xBF");
  if (bom) original.erase(0, 3);
  auto expected = toml::parse(original);
  auto pending = changes;
  for (const auto& [name, value] : changes) {
    const auto parsed = toml::parse("v = " + value);
    expected.insert_or_assign(name, *parsed.get("v"));
  }
  const auto newline =
      original.find("\r\n") == std::string::npos ? "\n" : "\r\n";
  std::istringstream input(original);
  std::string line, output;
  while (std::getline(input, line)) {
    const auto first = line.find_first_not_of(" \t");
    if (first != std::string::npos && line[first] == '[') {
      output += line + "\n";
      output.append(std::istreambuf_iterator<char>(input), {});
      break;
    }
    const auto equals = line.find('=');
    if (first < equals && equals != std::string::npos) {
      const auto key = line.substr(
          first, line.find_last_not_of(" \t", equals - 1) + 1 - first);
      if (auto it = pending.find(key); it != pending.end()) {
        const auto start = line.find_first_not_of(" \t", equals + 1);
        const auto end = line.find_first_of(" \t#\r", start);
        line.replace(start, end - start, it->second);
        pending.erase(it);
      }
    }
    output += line + "\n";
  }
  std::string prefix;
  for (const auto& [name, value] : pending)
    prefix += name + " = " + value + newline;
  output = prefix + output;
  if (toml::parse(output) != expected)
    throw std::runtime_error("Cannot safely update this TOML layout");
  auto temp = path;
  temp += ".display.tmp";
  try {
    std::ofstream file(temp, std::ios::binary);
    file.exceptions(std::ios::badbit | std::ios::failbit);
    if (bom) file << "\xEF\xBB\xBF";
    file << output;
    file.close();
    fs::rename(temp, path);
  } catch (...) {
    std::error_code ec;
    fs::remove(temp, ec);
    throw;
  }
}
}  // namespace skate1::display
