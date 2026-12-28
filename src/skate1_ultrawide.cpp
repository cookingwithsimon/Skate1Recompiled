// Skate 1 ultrawide / arbitrary aspect support.
//
// Addresses verified against default_82000000_01250000.bin and a 21:9 run.
//
//   0x82191258  double 16/9   projection x-scale (sub_8274F1B0) + fov-extents
//                             vector (sub_82740190). The ONLY two readers.
//                             == Skate 2's Xenia "21:9" patch target (0x82000BF0).
//   0x82191174  float  16/9   DO NOT PATCH: shared by front-end photo crops,
//                             camera FOV conversion, a special camera.
//   0x82190E98  float  4/3    DO NOT PATCH: generic 1.3333 (input curve etc.).
//
// HUD: the 2D camera at [0x83170A5C]+0x1600 is built once by sub_8242B040 with
// ortho(0..1280, 0..720) via bl sub_8274F5A0 at 0x8242B148. Widening l/r keeps the
// 1280x720 APT HUD canvas at 16:9 in the centre of a wider output.

#include "skate1_ultrawide.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/flags.h>  // fullscreen, window_width, window_height (as Skate 3 uses)
#include <rex/system/xmemory.h>

#if defined(_WIN32)
#include <Windows.h>
#endif

REXCVAR_DEFINE_BOOL(skate1_ultrawide, false, "Skate 1",
                    "Ultrawide / arbitrary aspect: Hor+ 3D projection at the window or "
                    "monitor aspect (output is stretched from the 1280x720 guest frame; "
                    "present_letterbox is turned off unless set explicitly)");
REXCVAR_DEFINE_DOUBLE(skate1_aspect_ratio, 0.0, "Skate 1",
                      "Target aspect for skate1_ultrawide (0 = derive from the "
                      "fullscreen monitor or window_width/window_height at boot)");
REXCVAR_DEFINE_BOOL(skate1_ultrawide_hud_16_9, true, "Skate 1",
                    "Keep the HUD and menus at 16:9 in the centre when ultrawide is on "
                    "(needs the midasm hooks; takes effect at boot)");

namespace {

constexpr double kSixteenNine = 16.0 / 9.0;
constexpr double kEpsilon = 0.01;
constexpr double kMaxAspect = 8.0;

constexpr uint32_t kProjectionAspectDouble = 0x82191258;  // double 16/9 (.rdata)
constexpr uint64_t kProjectionAspectOriginal = 0x3FFC71C71C71C71CULL;

double g_aspect = kSixteenNine;

struct DisplaySize {
  int32_t width = 0;
  int32_t height = 0;
};

#if defined(_WIN32)
std::optional<DisplaySize> QueryPrimaryMonitorSize() {
  POINT origin{0, 0};
  HMONITOR monitor = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
  MONITORINFO info{};
  info.cbSize = sizeof(info);
  if (!monitor || !GetMonitorInfo(monitor, &info)) return std::nullopt;
  const int32_t w = info.rcMonitor.right - info.rcMonitor.left;
  const int32_t h = info.rcMonitor.bottom - info.rcMonitor.top;
  if (w <= 0 || h <= 0) return std::nullopt;
  return DisplaySize{w, h};
}
#else
std::optional<DisplaySize> QueryPrimaryMonitorSize() { return std::nullopt; }
#endif

std::optional<DisplaySize> ResolveDisplaySize() {
  if (REXCVAR_GET(fullscreen)) return QueryPrimaryMonitorSize();
  const int32_t w = REXCVAR_GET(window_width);
  const int32_t h = REXCVAR_GET(window_height);
  if (w > 0 && h > 0) return DisplaySize{w, h};
  return std::nullopt;
}

bool UltrawideActive() { return REXCVAR_GET(skate1_ultrawide) && g_aspect > kSixteenNine + kEpsilon; }

bool HudFixActive() { return UltrawideActive() && REXCVAR_GET(skate1_ultrawide_hud_16_9); }

// Half of the extra virtual width, in HUD canvas units (canvas is 1280x720).
double HudExtraHalfWidth() { return (720.0 * g_aspect - 1280.0) * 0.5; }

uint8_t* GuestMembase() {
  auto* ks = rex::system::kernel_state();
  if (!ks || !ks->memory()) return nullptr;
  return ks->memory()->virtual_membase();
}

float LoadGuestF32(uint8_t* base, uint32_t addr) {
  const uint8_t* p = base + addr;
  const uint32_t u = (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
  float f;
  std::memcpy(&f, &u, 4);
  return f;
}

void StoreGuestF32(uint8_t* base, uint32_t addr, float f) {
  uint32_t u;
  std::memcpy(&u, &f, 4);
  uint8_t* p = base + addr;
  p[0] = uint8_t(u >> 24);
  p[1] = uint8_t(u >> 16);
  p[2] = uint8_t(u >> 8);
  p[3] = uint8_t(u);
}

// .rdata may be guest-protected read-only (XEX sections are protected per page
// descriptor), so unprotect around the write.
bool WriteGuestRdataU64(uint32_t addr, uint64_t value) {
  auto* ks = rex::system::kernel_state();
  if (!ks || !ks->memory()) return false;
  auto* memory = ks->memory();
  uint8_t* host = memory->virtual_membase() + addr;
  uint64_t original = 0;
  for (int i = 0; i < 8; ++i) original = (original << 8) | host[i];
  if (original == value) return true;
  if (original != kProjectionAspectOriginal) return false;

  auto* heap = memory->LookupHeap(addr);
  uint32_t old_protect = 0;
  const bool unprotected =
      heap && heap->Protect(addr, 8, rex::memory::kMemoryProtectRead | rex::memory::kMemoryProtectWrite,
                            &old_protect);

  if (!unprotected) return false;
  for (int i = 0; i < 8; ++i) host[i] = uint8_t(value >> (56 - 8 * i));  // big-endian
  return heap->Protect(addr, 8, old_protect);
}

uint64_t DoubleBits(double d) {
  uint64_t u;
  std::memcpy(&u, &d, 8);
  return u;
}

}  // namespace

double Skate1UltrawideAspect() { return UltrawideActive() ? g_aspect : kSixteenNine; }

void Skate1UltrawideConfigure() {
  g_aspect = kSixteenNine;
  if (!REXCVAR_GET(skate1_ultrawide)) return;

  double aspect = REXCVAR_GET(skate1_aspect_ratio);
  if (!(aspect > 0.0)) {
    if (auto size = ResolveDisplaySize()) aspect = double(size->width) / double(size->height);
  }
  if (!std::isfinite(aspect) || aspect <= kSixteenNine + kEpsilon) {
    REXLOG_INFO("skate1_ultrawide: target aspect {:.4f} is not wider than 16:9, off", aspect);
    return;
  }
  g_aspect = std::clamp(aspect, kSixteenNine, kMaxAspect);

  // The guest always renders a 1280x720 frame (hardcoded in sub_827546A0); the
  // presenter must stretch it to the window instead of pillarboxing it.
  if (!rex::cvar::HasNonDefaultValue("present_letterbox")) {
    rex::cvar::SetFlagByName("present_letterbox", "false");
  }
  REXLOG_INFO("skate1_ultrawide: aspect {:.4f}, HUD 16:9 {}", g_aspect,
              REXCVAR_GET(skate1_ultrawide_hud_16_9));
}

void Skate1UltrawideApplyGuestPatches() {
  if (!UltrawideActive()) return;  // leave the original constant untouched
  // Minimal option: one data write, no regen. Hor+ (vertical FOV unchanged).
  // Also feeds the frustum (planes are extracted from the view-proj matrix in
  // sub_827537D0) and the fov-extents vector in sub_82740190.
  if (!WriteGuestRdataU64(kProjectionAspectDouble, DoubleBits(g_aspect))) {
    REXLOG_WARN("skate1_ultrawide: could not write 0x{:08X}", kProjectionAspectDouble);
  }
}

// --- mid-asm hooks -------------------------------------------------------------

// 0x8242B148  bl sub_8274F5A0 (before). f1 = left, f2 = right of the HUD ortho:
// 0/1280 (widescreen) or 160/1120 (SD). Grow both sides so the 1280-wide canvas
// covers only the centre 16:9 of the output.
void Skate1UltrawideHudOrthoHook(PPCRegister& f1, PPCRegister& f2) {
  if (!HudFixActive()) return;
  const double center = (f1.f64 + f2.f64) * 0.5;
  const double half = (f2.f64 - f1.f64) * 0.5 * (g_aspect / kSixteenNine);
  f1.f64 = center - half;
  f2.f64 = center + half;
}

// 0x8242B738  bl sub_824250D8 (before), inside sub_8242B660 (full-screen colour
// quad used by sub_8242BA20, render pass 7: fades/clears). r5 -> 4 verts of
// 16 bytes (x,y,z,w) spanning x = 0..1280. Stretch them to the widened canvas so a
// fade covers the side areas too.
void Skate1UltrawideFullscreenQuadHook(PPCRegister& r5) {
  if (!HudFixActive()) return;
  uint8_t* base = GuestMembase();
  if (!base) return;
  const float extra = float(HudExtraHalfWidth());
  for (uint32_t i = 0; i < 4; ++i) {
    const uint32_t addr = r5.u32 + i * 16;
    const float x = LoadGuestF32(base, addr);
    StoreGuestF32(base, addr, x < 640.0f ? x - extra : x + extra);
  }
}

// Pause uses two untextured triangles centred on the origin. The regular
// fade hook sees a different draw. Only touch this exact six-vertex layout,
// after the copy into the command buffer, leaving the source HUD intact.
bool Skate1WidenPauseOverlay(uint8_t* vertices) {
  constexpr float x[] = {-640, -640, 640, 640, 640, -640};
  constexpr float y[] = {360, -360, -360, -360, 360, 360};
  for (unsigned i = 0; i < 6; ++i) {
    if (LoadGuestF32(vertices, 16 * i) != x[i] ||
        LoadGuestF32(vertices, 16 * i + 4) != y[i]) return false;
  }
  const float half = static_cast<float>(640.0 + HudExtraHalfWidth());
  for (unsigned i = 0; i < 6; ++i)
    StoreGuestF32(vertices, 16 * i, x[i] < 0 ? -half : half);
  return true;
}

void Skate1UltrawideOverlayHook(PPCRegister& last_x, PPCRegister& count) {
  if (count.u32 != 6 || !HudFixActive() || last_x.u32 < 80) return;
  if (auto* base = GuestMembase())
    Skate1WidenPauseOverlay(rex::memory::GuestPtr(base, last_x.u32 - 5 * 16));
}

// Alternative to the data write (no .rdata write, live-toggleable):
// 0x8274F250  lfd f0,0x1258(r4)   after_instruction = true
void Skate1UltrawideProjAspectHook(PPCRegister& f0) {
  if (UltrawideActive()) f0.f64 = g_aspect;
}
// 0x827403B8  lfd f12,0x1258(r11) after_instruction = true
void Skate1UltrawideFovExtentsAspectHook(PPCRegister& f12) {
  if (UltrawideActive()) f12.f64 = g_aspect;
}
