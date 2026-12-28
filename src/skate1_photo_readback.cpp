// skate1_photo_readback.cpp
//
// Black photos / MAG covers without a permanent GPU stall: turns on the SDK's
// exact-length resolve readback only while the game has a photo pending.
//
// Static analysis of default.xex (addresses are guest code):
//
//   0x830FCEA4   pointer to the replay/photo capture object (528 bytes, built
//                by sub_8232C390). Fields used here:
//                  +20   movie encoder pointer (null when not recording)
//                  +113  photo requested: sub_8232CF68, the shared entry point
//                        of replay photos, challenge photos and MAG covers
//                  +114  replay-save picture requested: sub_8232CB00
//                  +156  capture enabled (1 from the constructor)
//   sub_8232C4F8 its per-frame callback, called once per rendered frame (vtable
//                slot 4 via sub_82317748, sub_82463D20, and the renderer's
//                sub_8274B1C0 / sub_8274B440). With +113 or +114 set and no
//                encoder it copies the 640x360 texture with the CPU
//                (sub_82B16408), clears the flag, then JPEG-encodes covers or
//                posts "photo ready". The save flow encodes that same copy much
//                later, which is why a save trigger is too late.
//   sub_8274AD78 last step of both render functions; it runs even on frames
//                where the callback is skipped for a movie.
//
// So: when the callback finds a photo pending, force the readback and hold the
// callback back for kHoldFrames frames. The request is just a flag and the
// photo flow waits for "photo ready", so it simply arrives a little later. The
// texture lock inside sub_82B16408 waits on the texture's D3D fence, and the
// SDK copies resolves back before it processes later fences, so the pixels are
// in guest memory when the game reads them.

#include "skate1_photo_readback.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <string_view>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/gpu_plugin.h>

#include "generated/default/skate1_init.h"

REXCVAR_DEFINE_STRING(skate1_photo_readback, "auto", "Skate 1",
                      "GPU readback for photos and magazine covers. auto = only while a "
                      "photo is being taken; always = every frame (slow, use if photos are "
                      "still black); off = never (photos are black)")
    .allowed({"auto", "always", "off"})
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace {

using skate1::photo::Action;
using skate1::photo::Controller;
using skate1::photo::Mode;

constexpr std::string_view kModeCvar = "skate1_photo_readback";
// Keep the temporary override outside the saved cvar registry. The GPU thread
// reads the same atomic through rexruntime, including on Vulkan.
class CaptureLength final : public skate1::photo::ReadbackSetting {
 public:
  std::optional<int32_t> Get() override {
    return rex::system::CaptureResolveLength();
  }
  bool Set(int32_t value) override {
    rex::system::SetCaptureResolveLength(value);
    return true;
  }
};

CaptureLength g_length;
std::mutex g_mutex;  // guards g_controller
Controller g_controller{g_length};
std::atomic<Mode> g_mode{Mode::kAuto};
std::atomic<bool> g_idle{true};  // mirrors g_controller.idle()

Mode ParseMode(std::string_view text) {
  if (text == "always") return Mode::kAlways;
  if (text == "off") return Mode::kOff;
  return Mode::kAuto;
}

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// Same test, in the same order, as sub_8232C4F8 before it touches the texture.
bool PhotoPending(uint8_t* base, uint32_t object) {
  if (!REX_LOAD_U8(object + 113) && !REX_LOAD_U8(object + 114)) return false;
  return REX_LOAD_U32(object + 20) == 0 && REX_LOAD_U8(object + 156) != 0;
}

}  // namespace

void Skate1InitializePhotoReadback() {
  g_mode = ParseMode(rex::cvar::GetFlagByName(kModeCvar));
  rex::cvar::RegisterChangeCallback(
      kModeCvar, [](std::string_view, std::string_view value) { g_mode = ParseMode(value); });
}

void Skate1ShutdownPhotoReadback() {
  std::lock_guard lock(g_mutex);
  g_controller.Shutdown();
  g_idle = true;
}

#ifdef SKATE1_PLAYTEST
void Skate1TestCover(PPCContext&, uint8_t*);
#endif
REX_HOOK_RAW(sub_8232C4F8) {
#ifdef SKATE1_PLAYTEST
  Skate1TestCover(ctx, base);
#endif
  const uint32_t object = ctx.r3.u32;
  const bool pending = PhotoPending(base, object);
  const Mode mode = g_mode.load(std::memory_order_relaxed);
  if (!pending && mode != Mode::kAlways && g_idle.load(std::memory_order_relaxed)) {
    __imp__sub_8232C4F8(ctx, base);
    return;
  }

  bool armed_now = false;
  bool failed_now = false;
  Action action;
  {
    std::lock_guard lock(g_mutex);
    const bool was_armed = g_controller.armed();
    const bool was_idle = g_controller.idle();
    action = g_controller.BeforeCapture(mode, pending, NowMs());
    armed_now = !was_armed && g_controller.armed();
    failed_now = was_idle && !g_controller.armed() && !g_controller.idle();
    g_idle = g_controller.idle();
  }
  if (armed_now) REXLOG_INFO("Skate 1 photo: readback on (pending={})", pending);
  if (failed_now) {
    REXLOG_WARN("Skate 1 photo: could not arm readback");
  }
  if (action == Action::kHoldCapture) return;

  __imp__sub_8232C4F8(ctx, base);

  bool released = false;
  {
    std::lock_guard lock(g_mutex);
    const bool was_armed = g_controller.armed();
    g_controller.AfterCapture(PhotoPending(base, object));
    released = was_armed && !g_controller.armed();
    g_idle = g_controller.idle();
  }
  if (released) REXLOG_INFO("Skate 1 photo: captured, readback restored");
}

REX_HOOK_RAW(sub_8274AD78) {
  if (!g_idle.load(std::memory_order_relaxed)) {
    bool expired;
    {
      std::lock_guard lock(g_mutex);
      expired = g_controller.Watchdog(NowMs());
      g_idle = g_controller.idle();
    }
    if (expired) REXLOG_WARN("Skate 1 photo: capture timed out, readback restored");
  }
  __imp__sub_8274AD78(ctx, base);
}
