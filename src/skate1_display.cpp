#include <imgui.h>
#include <rex/cvar.h>
#include <rex/input/input_system.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/window.h>

#include <algorithm>
#include <cmath>
#include <functional>

#include "generated/default/skate1_init.h"
#include "skate1_app.h"
#include "skate1_display_config.h"

#ifdef SKATE1_NATIVE_GPU
REXCVAR_DEFINE_INT32(native_aa, 2, "Skate1", "Native edge smoothing (0 off, 1 low, 2 high)")
    .range(0, 2).lifecycle(rex::cvar::Lifecycle::kHotReload);
REXCVAR_DEFINE_INT32(native_brightness, 100, "Skate1", "Native brightness after display gamma (%)")
    .range(70, 110).lifecycle(rex::cvar::Lifecycle::kHotReload);
#endif

namespace {
using namespace rex;
using skate1::display::Changes;
using std::string;

struct Choice {
  string value, label;
};
struct Setting {
  string name, label, help;
  std::vector<Choice> choices;
  bool restart = false;
  int index = 0, saved = 0;
  void Step(int delta) {
    const int n = static_cast<int>(choices.size());
    index = (index + n + delta) % n;
  }
};

const std::vector<Choice> off_on = {{"false", "Off"}, {"true", "On"}};
class DisplayMenu final : public ui::ImGuiDialog {
 public:
  DisplayMenu(ui::ImGuiDrawer* drawer, input::InputSystem* input,
              std::filesystem::path path, std::function<void(bool)> close,
              bool fullscreen)
      : ImGuiDialog(drawer),
        input_(input),
        path_(std::move(path)),
        close_(std::move(close)) {
    pages_[0] = {
        {"fullscreen",
         "Display mode",
         "Switch between a window and the full display.",
         {{"false", "Windowed"}, {"true", "Fullscreen"}}},
        {"draw_resolution_scale_x",
         "Render resolution",
         "Higher resolutions sharpen detail and use more GPU memory.",
         {{"1", "1280 x 720"}, {"2", "2560 x 1440"}, {"3", "3840 x 2160"}},
         true},
        {"frame_rate_cap",
         "Frame limit",
         "Set a maximum frame rate. VSync can also limit the game.",
         {{"0", "Uncapped"},
          {"30", "30 FPS"},
          {"60", "60 FPS"},
          {"90", "90 FPS"},
          {"120", "120 FPS"},
          {"144", "144 FPS"}}},
        {"vsync", "VSync",
         "Synchronize frames with the display to reduce tearing.", off_on},
        {"show_fps_counter", "FPS counter",
         "Show frame rate during play. F2 also toggles this.", off_on},
#if defined(_WIN32)
        {"gpu_backend",
         "Graphics API",
         "Choose the renderer used on the next launch.",
         {{"auto", "Automatic"},
          {"d3d12", "Direct3D 12"},
          {"vulkan", "Vulkan"}},
         true},
#endif
    };
    pages_[1] = {
        {"scene_msaa_off",
         "Anti-aliasing",
         "4x MSAA smooths edges. Off improves performance.",
         {{"true", "Off"}, {"false", "4x MSAA"}}},
        {"anisotropic_override",
         "Texture filtering",
         "Keep angled surfaces sharp in the distance.",
         {{"-1", "Game default"},
          {"0", "Off"},
          {"2", "2x"},
          {"3", "4x"},
          {"4", "8x"},
          {"5", "16x"}},
         true},
        {"skate1_bloom", "Bloom",
         "Add glow around bright surfaces and light sources.", off_on},
        {"skate1_fisheye", "Fisheye lens",
         "Use the original curved skate camera lens.", off_on},
        {"skate1_field_of_view",
         "Field of view",
         "Adjust the skating camera. The original view is 60 degrees.",
         {}},
    };
    for (int fov = 40; fov <= 110; fov += 5)
      pages_[1].back().choices.push_back(
          {std::to_string(fov), std::to_string(fov) + " deg"});
    // Vulkan is the only Xenos backend on macOS and Linux.
#if defined(_WIN32)
    const bool vulkan = cvar::GetFlagByName("gpu_backend") == "vulkan";
#else
    constexpr bool vulkan = true;
#endif
    if (vulkan) {
      pages_[1][0] = {"vulkan_aa", "Anti-aliasing",
                      "Low and High smooth edges in one pass. 4x MSAA costs more.",
                      {{"0", "Off"}, {"1", "Low"}, {"2", "High"}, {"msaa", "4x MSAA"}}};
    }
#ifdef SKATE1_NATIVE_GPU
    pages_[1].push_back(
        {"native_gpu",
         "Renderer",
         "Native uses Vulkan and replaces MSAA with edge smoothing.",
         {{"false", "Xenos"}, {"true", "Native (beta)"}},
         true});
    if (cvar::Query<bool>("native_gpu_present") &&
        cvar::Query<bool>("native_gpu")) {
      pages_[0][1] = {"native_gpu_render_scale", "Render resolution",
                      "Set native scene detail. Higher resolutions use more GPU memory.",
                      {{"100", "1280 x 720"}, {"150", "1920 x 1080"},
                       {"200", "2560 x 1440"}, {"300", "3840 x 2160"}}};
      pages_[1][0] = {"native_aa", "Anti-aliasing",
                      "Smooth jagged edges in the final image.",
                      {{"0", "Off"}, {"1", "Low"}, {"2", "High"}}};
      pages_[1][1] = {"native_brightness", "Brightness",
                      "Adjust the image after the game's brightness setting. 100% is neutral.",
                      {}};
      for (int level = 70; level <= 110; level += 5)
        pages_[1][1].choices.push_back(
            {std::to_string(level), std::to_string(level) + "%"});
    }
#endif
    toml::table config;
    try {
      if (std::filesystem::exists(path_))
        config = toml::parse_file(path_.string());
    } catch (const std::exception&) {
      status_ = "Cannot read settings. Check skate1.toml.";
    }
    for (auto& page : pages_)
      for (auto& row : page) {
        string value = cvar::GetFlagByName(row.name);
        if (row.name == "vulkan_aa") {
          if (!cvar::Query<bool>("scene_msaa_off")) value = "msaa";
          const auto effect = config["swap_post_effect"].value_or(
              cvar::GetFlagByName("swap_post_effect"));
          if (effect == "fxaa" || effect == "fxaa_extreme") {
            value = effect;
            row.choices.push_back({effect, "FXAA (custom)"});
          }
        }
        if (row.name == "fullscreen") value = fullscreen ? "true" : "false";
        if (row.name == "skate1_field_of_view")
          value =
              std::to_string(int(std::round(cvar::Query<double>(row.name))));
        if (row.restart) {
          if (auto b = config[row.name].value_exact<bool>())
            value = *b ? "true" : "false";
          if (auto n = config[row.name].value_exact<int64_t>())
            value = std::to_string(*n);
          if (auto s = config[row.name].value<string>()) value = *s;
          if (row.name == "draw_resolution_scale_x") {
            const auto y = config["draw_resolution_scale_y"].value_or(
                cvar::Query<int32_t>("draw_resolution_scale_y"));
            if (std::to_string(y) != value) value = "Custom";
          }
        }
        auto it =
            std::find_if(row.choices.begin(), row.choices.end(),
                         [&](const Choice& c) { return c.value == value; });
        row.saved = row.index = int(it - row.choices.begin());
        if (it == row.choices.end()) row.choices.push_back({value, "Custom"});
      }
    input_->AddUIInputBlocker();
  }
  ~DisplayMenu() override { input_->RemoveUIInputBlocker(); }

 private:
  void Apply() {
    Changes updates;
    bool restart = false;
    for (auto& page : pages_)
      for (auto& row : page) {
        if (row.saved == row.index) continue;
        const auto& value = row.choices[row.index].value;
        updates[row.name] =
            row.name == "gpu_backend" ? "'" + value + "'" : value;
        if (row.name == "skate1_field_of_view") updates[row.name] += ".0";
        if (row.name == "vulkan_aa") {
          skate1::display::VulkanAntiAliasing(updates, value);
          if (cvar::GetFlagByName("swap_post_effect") != "none") {
            updates["swap_post_effect"] = "'none'";
            restart = true;
          }
        }
        if (row.name == "native_gpu_render_scale")
          skate1::display::NativeResolution(updates, value);
        if (row.name == "draw_resolution_scale_x") {
          updates["draw_resolution_scale_y"] = value;
          updates["resolution_scale"] = value;
        }
        if (row.name == "native_gpu") {
          updates["native_gpu_present"] = updates["native_gpu_render"] = value;
        }
        restart |= row.restart;
      }
    if (updates.empty()) return;
#ifdef SKATE1_NATIVE_GPU
    const auto& renderer = pages_[1].back();
    const auto& resolution = pages_[0][1];
    if (renderer.choices[renderer.index].value == "true" &&
        resolution.name == "draw_resolution_scale_x" &&
        (updates.contains("native_gpu") || updates.contains("draw_resolution_scale_x") ||
         updates.contains("scene_msaa_off"))) {
      const auto& scale = resolution.choices[resolution.index].value;
      if (scale != "1" && scale != "2" && scale != "3") {
        status_ = "Select a standard render resolution before switching to Native.";
        return;
      }
      skate1::display::NativeResolution(updates, scale + "00");
      restart = true;
    }
#endif
    try {
      skate1::display::Save(path_, updates);
    } catch (const std::exception& e) {
      REXLOG_ERROR("Display settings save failed: {}", e.what());
      status_ = "Save failed. Check skate1.toml and file permissions.";
      return;
    }
    for (auto& page : pages_)
      for (auto& row : page) {
        if (row.saved == row.index) continue;
        if (row.name == "vulkan_aa") {
          if (!cvar::SetFlagByName("scene_msaa_off", updates.at("scene_msaa_off")))
            restart = true;
          if (row.choices.back().value.starts_with("fxaa")) row.choices.pop_back();
        }
        if (!row.restart &&
            !cvar::SetFlagByName(row.name, updates.at(row.name)))
          restart = true;
        row.saved = row.index;
      }
    status_ = restart ? "Saved. Restart the game to finish applying changes."
                      : "Settings applied";
    REXLOG_INFO("Display menu saved {} settings", updates.size());
  }

  void OnDraw(ImGuiIO& io) override;
  input::InputSystem* input_;
  std::filesystem::path path_;
  std::function<void(bool)> close_;
  std::vector<Setting> pages_[2];
  string status_;
  int tab_ = 0, row_ = 0;
  uint16_t previous_ = 0xffff;
  bool quit_ = false;
};

void DisplayMenu::OnDraw(ImGuiIO& io) {
  input::X_INPUT_GAMEPAD pad{};
  input_->GetUiGamepadState(&pad);
  uint16_t held = pad.buttons;
  if (int16_t(pad.thumb_ly) > 18000) held |= 1;
  if (int16_t(pad.thumb_ly) < -18000) held |= 2;
  if (int16_t(pad.thumb_lx) < -18000) held |= 4;
  if (int16_t(pad.thumb_lx) > 18000) held |= 8;
  const auto pressed = held & ~previous_;
  previous_ = held;
  auto key = [pressed](uint16_t button, ImGuiKey k) {
    return (pressed & button) || ImGui::IsKeyPressed(k, false);
  };
  const bool back = key(0x2000, ImGuiKey_Escape);
  const bool confirm = key(0x1000, ImGuiKey_Enter);
  if (back) {
    if (quit_)
      quit_ = false;
    else
      close_(false);
    return;
  }
  if (key(0x8000, ImGuiKey_Q)) quit_ = !quit_;

  // Fixed design coordinates, scaled to the current drawable (including DPI).
  const float s =
      std::min({io.DisplaySize.x / 770.f, io.DisplaySize.y / 600.f, 1.65f});
  if (s <= 0) return;
  const ImVec2 start((io.DisplaySize.x - 690 * s) / 2,
                     (io.DisplaySize.y - 536 * s) / 2);
  auto pt = [&](float x, float y) {
    return ImVec2(start.x + x * s, start.y + y * s);
  };
  constexpr auto paper = IM_COL32(237, 236, 222, 255),
                 ink = IM_COL32(21, 25, 24, 255);
  constexpr auto lime = IM_COL32(197, 239, 52, 255),
                 muted = IM_COL32(173, 181, 171, 255);
  ImGui::SetNextWindowPos({0, 0});
  ImGui::SetNextWindowSize(io.DisplaySize);
  ImGui::SetNextWindowBgAlpha(.53f);
  ImGui::Begin("##SkateDisplay", nullptr,
               ImGuiWindowFlags_NoDecoration |
                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                   ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollWithMouse);
  auto* draw = ImGui::GetWindowDrawList();
  auto box = [&](float x, float y, float w, float h, ImU32 color) {
    draw->AddRectFilled(pt(x, y), pt(x + w, y + h), color);
  };
  auto text = [&](float x, float y, const string& str, float size, ImU32 color,
                  bool bold = false) {
    ImGui::PushFont(
        bold ? imgui_drawer()->ui_font_bold() : imgui_drawer()->ui_font(),
        size * s);
    draw->AddText(pt(x, y), color, str.c_str());
    ImGui::PopFont();
  };
  auto hit = [&](float x, float y, float w, float h) {
    return ImGui::IsMouseHoveringRect(pt(x, y), pt(x + w, y + h));
  };
  auto click = [&](float x, float y, float w, float h) {
    return hit(x, y, w, h) && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
  };
  box(8, 9, 690, 536, IM_COL32(0, 0, 0, 105));
  box(0, 0, 690, 536, ink);
  box(0, 0, 9, 68, lime);
  text(26, 12, "SETTINGS", 35, paper, true);
  text(550, 25, "SKATE   //   PC", 15, lime, true);
  if (quit_) {
    box(0, 68, 690, 386, paper);
    text(28, 175, "QUIT GAME?", 37, ink, true);
    text(30, 231, "Unsaved game progress and unapplied settings will be lost.",
         19, ink);
    text(30, 482, "[B]  Cancel  /  Esc", 19, paper, true);
    box(458, 471, 208, 46, lime);
    text(473, 482, "[A]  Quit  /  Enter", 19, ink, true);
    if (confirm || click(458, 471, 208, 46))
      close_(true);
    else if (click(20, 470, 214, 50))
      quit_ = false;
    ImGui::End();
    return;
  }
  if (key(0x300, ImGuiKey_Tab) || click(24 + 170 * (1 - tab_), 68, 168, 42)) {
    tab_ ^= 1;
    row_ = 0;
  }
  for (int i = 0; i < 2; ++i) {
    const int x = 24 + 170 * i;
    box(x, 68, 168, 42, tab_ == i ? paper : IM_COL32(54, 59, 54, 255));
    text(x + 22, 78, i ? "GRAPHICS" : "DISPLAY", 18, tab_ == i ? ink : muted,
         true);
  }
  text(436, 80, "LB  /  RB      or      Tab", 16, muted);
  auto& rows = pages_[tab_];
  const int n = int(rows.size());
  if (key(1, ImGuiKey_UpArrow)) row_ = (row_ + n - 1) % n;
  if (key(2, ImGuiKey_DownArrow)) row_ = (row_ + 1) % n;
  box(0, 110, 690, 310, paper);
  for (int i = 0; i < n; ++i) {
    auto& r = rows[i];
    const int y = 122 + i * 48;
    if (hit(16, y, 658, 46) &&
        (io.MouseDelta.x || io.MouseDelta.y || ImGui::IsMouseClicked(0)))
      row_ = i;
    const bool focus = row_ == i;
    if (focus) {
      int d =
          int(key(8, ImGuiKey_RightArrow)) - int(key(4, ImGuiKey_LeftArrow));
      if (click(16, y, 658, 46)) d = io.MousePos.x < pt(509, 0).x ? -1 : 1;
      if (d) {
        r.Step(d);
        status_.clear();
      }
      box(16, y, 658, 46, lime);
    }
    box(26, y + 46, 636, 1, IM_COL32(0, 0, 0, 30));
    text(32, y + 10, r.label + (r.index == r.saved ? "" : "  *"), 20, ink,
         focus);
    text(361, y + 10, "<", 19, ink, true);
    text(401, y + 10, r.choices[r.index].label, 20, ink, true);
    text(638, y + 10, ">", 19, ink, true);
  }
  const auto& current = rows[row_];
  text(26, 427, current.help, 16, paper);
  if (!status_.empty())
    text(26, 449, status_, 15, lime, true);
  else if (current.restart)
    text(26, 449, "Requires a game restart", 15, lime, true);
  text(25, 489, "[B] Back   Esc", 17, paper, true);
  text(222, 489, "[Y] Quit game   Q", 17, muted, true);
  box(450, 478, 216, 42, lime);
  text(467, 488, "[A] Apply   Enter", 18, ink, true);
  if (click(16, 475, 183, 51))
    close_(false);
  else if (click(211, 475, 217, 51))
    quit_ = true;
  else if (confirm || click(450, 478, 216, 42))
    Apply();
  ImGui::End();
}
}  // namespace

void Skate1App::SetupDisplayMenu() {
  if (!imgui_drawer() || !runtime()->input_system()) return;
  if (rex::cvar::Query<bool>("quit_dialog")) {
    auto* input =
        static_cast<rex::input::InputSystem*>(runtime()->input_system());
    input->SetMenuChordCallback([this] {
      app_context().CallInUIThreadDeferred([this] { ShowDisplayMenu(); });
    });
  }
}

void Skate1App::ShowDisplayMenu() {
  if (display_menu_ || !imgui_drawer() || !runtime() ||
      !runtime()->input_system())
    return;
  display_menu_ = std::make_unique<DisplayMenu>(
      imgui_drawer(),
      static_cast<rex::input::InputSystem*>(runtime()->input_system()),
      settings_path_,
      [this](bool quit) {
        app_context().CallInUIThreadDeferred([this, quit] {
          display_menu_.reset();
          if (quit && window()) window()->RequestClose();
        });
      },
      window()->IsFullscreen());
  REXLOG_INFO("Display menu opened");
}

void Skate1App::OnKeyDown(rex::ui::KeyEvent& e) {
  if (e.virtual_key() == rex::ui::VirtualKey::kF1) {
    if (!e.prev_state()) {
      if (display_menu_)
        display_menu_.reset();
      else
        ShowDisplayMenu();
    }
    e.set_handled(true);
  } else if (!display_menu_) {
    rex::ui::ProcessKeyEvent(e);
  }
}

void Skate1App::OnShutdown() {
  display_menu_.reset();
  Skate1ShutdownPhotoReadback();
}
