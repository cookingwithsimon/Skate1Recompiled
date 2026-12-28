// skate1_present_interval.cpp
//
// Optional present-interval override for Skate 1 (counterpart of the Skate 2
// Xenia "60 FPS" patch). Hooked at 0x82CCBAA4 (lwz r10,0x3504(r31) in the D3D
// swap sub_82CCB9F0), after_instruction = true. See config/skate1_functions.toml.
//
// Skate 1 never sets an interval other than the default (0 = 1 vblank). Its
// simulation runs on a 60 Hz waitable-timer heartbeat with a fixed 1/60 tick,
// so this hook only changes how often frames are presented, never game speed.
// Use case: video_mode_refresh_rate = 120 + skate1_vsync_half_rate = true gives
// an evenly paced 60 FPS (each sim state shown once) instead of 120 FPS of
// doubled frames.
//
// Skate1InitializePresentInterval() is called from Skate1App::OnPostSetup().

#include <atomic>
#include <cstdint>
#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc.h>
#include "skate1_pacing.h"

REXCVAR_DEFINE_BOOL(skate1_vsync_half_rate, false, "Skate 1",
                    "Present every second vblank (D3D interval 2). At 120 Hz this "
                    "gives an evenly paced 60 FPS. Does not change game speed.")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

namespace {

std::atomic<bool> g_half_rate{false};

}  // namespace

void Skate1InitializePresentInterval() {
  if (!REXCVAR_GET(skate1_vsync_half_rate)) return;
  const double hz = rex::cvar::Query<double>("video_mode_refresh_rate");
  const bool vsync = rex::cvar::Query<bool>("vsync");
  const int cap = rex::cvar::Query<int32_t>("frame_rate_cap");
  if (!skate1::CanUseHalfRate(hz, vsync, cap)) {
    REXLOG_WARN("Ignoring half rate. Requires 120 Hz, vsync and no frame cap "
                "(got {} Hz, vsync {}, cap {})", hz, vsync, cap);
    return;
  }
  REXLOG_INFO("Skate 1 half-rate presentation enabled at {} Hz", hz);
  g_half_rate.store(true, std::memory_order_relaxed);
}

// Midasm hook: r10 holds dev->PresentInterval as just loaded.
void Skate1PresentIntervalHook(PPCRegister& r10) {
  if (!g_half_rate.load(std::memory_order_relaxed)) return;
  r10.u64 = skate1::PresentInterval(r10.u32, true);
}
