// skate1 - ReXGlue Recompiled Project
//
// Customize your app by overriding virtual hooks from rex::ReXApp.

#pragma once

#include <rex/filesystem.h>
#include <rex/rex_app.h>

#include "skate1_ultrawide.h"
#include "skate1_photo_readback.h"
#ifdef SKATE1_NATIVE_GPU
#include "native_gpu.h"
#endif

// skate1_present_interval.cpp
void Skate1InitializePresentInterval();
#ifdef SKATE1_PLAYTEST
void Skate1StartPlaytest(rex::Runtime* runtime);
#endif

class Skate1App : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(
      rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<Skate1App>(new Skate1App(ctx, "skate1",
        skate1_PPCImageConfig));
  }

  // Override virtual hooks for customization:
  // void OnPostInitLogging() override {}
  // void OnPreSetup(rex::RuntimeConfig& config) override {}
  // void OnLoadXexImage(std::string& xex_image) override {}
  void OnKeyDown(rex::ui::KeyEvent& event) override;
  std::string GetWindowTitle() const override {
    return ReXApp::GetWindowTitle() + "   |   F1 Settings";
  }
  // Portable layout: a relative (or missing) game_data_root resolves next to
  // the exe instead of the working directory, and a portable.txt beside the
  // exe keeps saves and caches in the exe folder too.
  void OnConfigurePaths(rex::PathConfig& paths) override {
    settings_path_ = paths.config_path;
    const auto exe_dir = rex::filesystem::GetExecutableFolder();
    if (paths.game_data_root.empty()) paths.game_data_root = exe_dir / "game";
    if (paths.game_data_root.is_relative())
      paths.game_data_root = exe_dir / paths.game_data_root;
    if (std::filesystem::exists(exe_dir / "portable.txt")) {
      paths.user_data_root = exe_dir / "userdata";
      paths.cache_root = paths.user_data_root / "cache";
    }
    // Early, before the presenter reads present_letterbox.
    Skate1UltrawideConfigure();
  }

  // XEX is loaded and mapped; the guest has not started yet.
  void OnPostSetup() override {
#ifdef SKATE1_NATIVE_GPU
    StartNativeGpu(runtime());
#endif
    Skate1UltrawideApplyGuestPatches();
    Skate1InitializePresentInterval();
    Skate1InitializePhotoReadback();
#ifdef SKATE1_PLAYTEST
    Skate1StartPlaytest(runtime());
#endif
    SetupDisplayMenu();
  }

  void OnShutdown() override;

 private:
  void SetupDisplayMenu();
  void ShowDisplayMenu();
  std::filesystem::path settings_path_;
  std::unique_ptr<rex::ui::ImGuiDialog> display_menu_;
};
