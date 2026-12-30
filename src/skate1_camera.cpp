// skate1_camera.cpp - Skate 1 QoL: skating camera FOV, follow distance, height.
//
// Hook entries: config/skate1_functions.toml ([[midasm_hook]]).
//
// See config/skate1_functions.toml for the addresses and register layout.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/ppc.h>
#include <rex/system/kernel_state.h>
#include "skate1_pacing.h"

REXCVAR_DEFINE_DOUBLE(skate1_field_of_view, 60.0, "Skate 1",
                      "Skating camera field of view in degrees (60 = original). "
                      "Scales the game camera's own FOV, so shot changes are kept")
    .range(40.0, 110.0);
REXCVAR_DEFINE_DOUBLE(skate1_camera_distance_scale, 1.0, "Skate 1",
                      "Skating camera follow distance multiplier (1 = original)")
    .range(0.5, 2.5);
REXCVAR_DEFINE_DOUBLE(skate1_camera_height_offset, 0.0, "Skate 1",
                      "Raise the skating camera by this many metres (0 = original)")
    .range(-0.5, 2.0);

namespace {

constexpr double kOriginalFovDegrees = 60.0;  // CameraState ctor default (0x8213685C)
constexpr double kEpsilon = 1e-4;

// Guest layout (Skate 1).
constexpr uint32_t kCameraGraphName = 0x830FCDD8;  // char[], "Default" in normal play
constexpr uint32_t kMgrGameCamerasBegin = 0x1268;  // eastl::vector<GameCamera*>
constexpr uint32_t kMgrGameCamerasEnd = 0x126C;
constexpr uint32_t kGameCameraPositioner = 0x4A24;  // LogicalCameraPositioner*
constexpr uint32_t kPositionerMode = 0x208;         // 0 = replay01..04 cameras
constexpr uint32_t kSlotStateFromCursor = 0xC8;     // r31 - 0xC8 = slot CameraState
constexpr uint32_t kSlotCameraIndexFromCursor = 8;  // [r31 - 8] = GameCamera index
constexpr uint32_t kStateFov = 0xA0;                // float, degrees
constexpr uint32_t kStatePosY = 0x34;               // transform 0, position row y
constexpr uint32_t kStatePos2Y = 0x74;              // transform 1, position row y

uint8_t* GuestMembase() {
  auto* ks = rex::system::kernel_state();
  if (!ks || !ks->memory()) return nullptr;
  return ks->memory()->virtual_membase();
}

bool PlausibleGuestPtr(uint32_t addr) { return addr >= 0x00010000u && addr < 0xE0000000u; }

uint32_t LoadU32(const uint8_t* base, uint32_t addr) {
  uint32_t raw;
  std::memcpy(&raw, base + addr, 4);
  return __builtin_bswap32(raw);
}

float LoadF32(const uint8_t* base, uint32_t addr) {
  const uint32_t u = LoadU32(base, addr);
  float f;
  std::memcpy(&f, &u, 4);
  return f;
}

void StoreF32(uint8_t* base, uint32_t addr, float f) {
  uint32_t u;
  std::memcpy(&u, &f, 4);
  u = __builtin_bswap32(u);
  std::memcpy(base + addr, &u, 4);
}

double FovRatio() {
  const double deg = REXCVAR_GET(skate1_field_of_view);
  if (!std::isfinite(deg) || std::abs(deg - kOriginalFovDegrees) < kEpsilon) return 1.0;
  return std::clamp(deg, 40.0, 110.0) / kOriginalFovDegrees;
}

double DistanceScale() {
  const double s = REXCVAR_GET(skate1_camera_distance_scale);
  if (!std::isfinite(s) || std::abs(s - 1.0) < kEpsilon) return 1.0;
  return std::clamp(s, 0.5, 2.5);
}

double HeightOffset() {
  const double h = REXCVAR_GET(skate1_camera_height_offset);
  if (!std::isfinite(h) || std::abs(h) < kEpsilon) return 0.0;
  return std::clamp(h, -0.5, 2.0);
}

// The replay camera sets are GameCameras built from replay01..04_cameragraph.xml.
// When the active graph itself is a replay set, leave everything alone.
bool ReplayGraphActive(const uint8_t* base) {
  return std::memcmp(base + kCameraGraphName, "replay", 6) == 0;
}

// Player skating camera: GameCamera created from the current (non-replay) graph.
// Its positioner mode is 1 or 2; the four extra replay cameras are created with 0
// and never leave it (sub_823B57D0 returns early on 0).
bool IsPlayerGameCamera(const uint8_t* base, uint32_t game_camera) {
  if (!PlausibleGuestPtr(game_camera)) return false;
  const uint32_t positioner = LoadU32(base, game_camera + kGameCameraPositioner);
  if (!PlausibleGuestPtr(positioner)) return false;
  if (LoadU32(base, positioner + kPositionerMode) == 0) return false;
  return !ReplayGraphActive(base);
}

double ScaledFov(double native_degrees, double ratio) {
  if (!std::isfinite(native_degrees) || native_degrees < 10.0 || native_degrees > 170.0) {
    return native_degrees;  // not a plausible FOV in degrees: leave it alone
  }
  return std::clamp(native_degrees * ratio, 20.0, 150.0);
}

}  // namespace

// 0x823ABC24 (sub_823ABBC8, after CameraState copy GameCamera -> view slot).
void Skate1CameraViewSlotHook(PPCRegister& r29, PPCRegister& r30, PPCRegister& r31) {
  skate1::RecordCameraUpdate();
  if (r30.u32 != 0) return;  // main view slot only (1..4 = extra replay views)
  const double ratio = FovRatio();
  const double height = HeightOffset();
  if (ratio == 1.0 && height == 0.0) return;

  uint8_t* base = GuestMembase();
  if (!base) return;
  const uint32_t mgr = r29.u32;
  const uint32_t cursor = r31.u32;
  if (!PlausibleGuestPtr(mgr) || !PlausibleGuestPtr(cursor)) return;

  const uint32_t state = cursor - kSlotStateFromCursor;
  const uint32_t index = LoadU32(base, cursor - kSlotCameraIndexFromCursor);
  const uint32_t begin = LoadU32(base, mgr + kMgrGameCamerasBegin);
  const uint32_t end = LoadU32(base, mgr + kMgrGameCamerasEnd);
  if (!PlausibleGuestPtr(begin) || end < begin || index >= (end - begin) / 4) return;
  if (!IsPlayerGameCamera(base, LoadU32(base, begin + index * 4))) return;

  if (ratio != 1.0) {
    const float fov = LoadF32(base, state + kStateFov);
    StoreF32(base, state + kStateFov, float(ScaledFov(fov, ratio)));
  }
  if (height != 0.0) {
    // The slot is re-copied from the GameCamera every frame, so this never compounds.
    // Both transforms get the same lift so any difference between them is kept.
    StoreF32(base, state + kStatePosY, float(LoadF32(base, state + kStatePosY) + height));
    StoreF32(base, state + kStatePos2Y, float(LoadF32(base, state + kStatePos2Y) + height));
  }
}

// 0x823AB10C after `lfs f1,0xA0(r30)` in CameraManager::Update (sub_823AB048);
// f1 goes to BasicCamera::SetFOV. r30 = front GameCamera.
void Skate1CameraBasicFovHook(PPCRegister& f1, PPCRegister& r30) {
  const double ratio = FovRatio();
  if (ratio == 1.0) return;
  const uint8_t* base = GuestMembase();
  if (!base || !IsPlayerGameCamera(base, r30.u32)) return;
  f1.f64 = double(float(ScaledFov(f1.f64, ratio)));
}

// 0x823B2BC0 before `stfs f0,0x1D0(r10)` in the GameCamera update (sub_823B2940).
// f0 = current shot ArmLength, r10 = LogicalCameraPositioner. Runs on the camera job.
void Skate1CameraArmLengthHook(PPCRegister& f0, PPCRegister& r10) {
  const double scale = DistanceScale();
  if (scale == 1.0) return;
  const uint8_t* base = GuestMembase();
  if (!base || !PlausibleGuestPtr(r10.u32)) return;
  if (LoadU32(base, r10.u32 + kPositionerMode) == 0 || ReplayGraphActive(base)) return;
  const double arm = f0.f64;
  if (!std::isfinite(arm) || arm <= 0.0 || arm > 100.0) return;
  f0.f64 = double(float(arm * scale));
}
