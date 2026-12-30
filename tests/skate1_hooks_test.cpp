#include <catch2/catch_test_macros.hpp>
#include <array>
#include <bit>
#include <cmath>
#include <rex/cvar.h>
#include <rex/input/stick_input.h>
#include <rex/ppc.h>
#include "skate1_pacing.h"
#include "skate1_ultrawide.h"

REXCVAR_DECLARE(bool, skate1_skip_intro_logos);
REXCVAR_DECLARE(bool, skate1_fisheye);
REXCVAR_DECLARE(bool, skate1_bloom);
REXCVAR_DECLARE(bool, skate1_ultrawide);
REXCVAR_DECLARE(double, skate1_aspect_ratio);
bool Skate1SkipIntroLogoHook(PPCRegister&);
void Skate1PostFxFlagsHook(PPCRegister&);
void Skate1UltrawideHudOrthoHook(PPCRegister&, PPCRegister&);

TEST_CASE("Right stick gestures keep both axes from the same source", "[skate1]") {
  using namespace rex::input;
  X_INPUT_GAMEPAD pad{}, mouse{}, result{};
  mouse.thumb_rx = 32767;
  mouse.thumb_ry = 32767;
  for (bool mouse_first : {false, true}) {
    for (auto y : {-32768, -19000, 18000, 32767}) {
      RightStickSource stick;
      pad.thumb_rx = -49;
      pad.thumb_ry = int16_t(y);
      if (mouse_first) stick.Observe(mouse, true);
      stick.Observe(pad, false);
      if (!mouse_first) stick.Observe(mouse, true);
      stick.Apply(result);
      CHECK(int16_t(result.thumb_rx) == -49);
      CHECK(int16_t(result.thumb_ry) == y);
    }
  }
  RightStickSource released;
  pad.thumb_ry = -645;
  released.Observe(pad, false);
  released.Observe(mouse, true);
  released.Apply(result);
  CHECK(int16_t(result.thumb_rx) == 32767);
  CHECK(int16_t(result.thumb_ry) == 32767);
}

TEST_CASE("A missing XInput report cannot extend a hold past a real release", "[skate1]") {
  using namespace rex::input;
  RecentStick slot;
  X_INPUT_STATE pad{}, result{};
  CHECK_FALSE(slot.Recover(0, result));
  pad.gamepad.thumb_ry = -32768;
  slot.Record(100, pad);
  CHECK(slot.Recover(117, result));
  CHECK(int16_t(result.gamepad.thumb_ry) == -32768);
  CHECK(slot.Recover(134, result));
  CHECK_FALSE(slot.Recover(135, result));
  pad.gamepad.thumb_ry = 32767;
  slot.Record(140, pad);
  CHECK(slot.Recover(141, result));
  CHECK(int16_t(result.gamepad.thumb_ry) == 32767);
  slot.Record(142, {});
  CHECK(slot.Recover(143, result));
  CHECK(int16_t(result.gamepad.thumb_ry) == 0);
}

TEST_CASE("Menu pacing keeps gameplay and lower caps intact", "[skate1]") {
  using skate1::EffectiveFrameCap;
  using namespace std::chrono_literals;
  for (auto presence : {0u, 3u, 5u}) {
    CHECK(EffectiveFrameCap(0, presence, 100ms) == 30);
    CHECK(EffectiveFrameCap(144, presence, 1s) == 30);
    CHECK(EffectiveFrameCap(24, presence, 1s) == 24);
    CHECK(EffectiveFrameCap(144, presence, 99ms) == 144);
    CHECK(EffectiveFrameCap(0, presence, 0ms) == 0);
  }
  for (auto presence : {UINT32_MAX, 0xDu, 4u}) {
    CHECK(EffectiveFrameCap(0, presence, 2s) == 0);
    CHECK(EffectiveFrameCap(144, presence, 2s) == 144);
  }
}

TEST_CASE("Skate1 frame cap keeps its cadence and recovers from late swaps", "[skate1]") {
  using namespace std::chrono_literals;
  using skate1::NextFrameDeadline;
  constexpr auto period = 33333333ns;
  const auto start = skate1::SwapClock::time_point{} + 1s;
  auto deadline = NextFrameDeadline({}, start, period);
  CHECK(deadline == start + period);
  for (int i = 0; i < 300; ++i)
    deadline = NextFrameDeadline(deadline, deadline + 500us, period);
  CHECK(deadline == start + 301 * period);
  const auto late = deadline + period / 4;
  CHECK(NextFrameDeadline(deadline, late, period) == late + period);
  CHECK(NextFrameDeadline(deadline, late + 2s, period) == late + 2s + period);
}

TEST_CASE("Skate1 half rate requires a matching display and no cap", "[skate1]") {
  CHECK(skate1::CanUseHalfRate(120, true, 0));
  CHECK(skate1::CanUseHalfRate(119.88, true, 0));
  CHECK_FALSE(skate1::CanUseHalfRate(60, true, 0));
  CHECK_FALSE(skate1::CanUseHalfRate(120, false, 0));
  CHECK_FALSE(skate1::CanUseHalfRate(120, true, 30));
  CHECK(skate1::PresentInterval(0, true) == 2);
  CHECK(skate1::PresentInterval(1, false) == 1);
  CHECK(skate1::PresentInterval(3, true) == 3);
}

TEST_CASE("Skate1 skips only the two startup clips", "[skate1]") {
  PPCRegister reg{};
  REXCVAR_SET(skate1_skip_intro_logos, true);
  for (unsigned i = 0; i < 6; ++i) {
    reg.u32 = i;
    CHECK(Skate1SkipIntroLogoHook(reg) == (i < 2));
  }
  reg.u32 = 0;
  REXCVAR_SET(skate1_skip_intro_logos, false);
  CHECK_FALSE(Skate1SkipIntroLogoHook(reg));
}

TEST_CASE("Skate1 effects preserve menus and unrelated post-processing flags", "[skate1]") {
  PPCRegister flags{};
  for (bool bloom : {false, true}) {
    for (bool warp : {false, true}) {
      REXCVAR_SET(skate1_fisheye, warp);
      REXCVAR_SET(skate1_bloom, bloom);
      flags.u32 = 15;
      Skate1PostFxFlagsHook(flags);
      CHECK(flags.u32 == (5u | (bloom ? 2u : 0u) | (warp ? 8u : 0u)));
      flags.u32 = 31;
      Skate1PostFxFlagsHook(flags);
      CHECK(flags.u32 == 31);
    }
  }
}

TEST_CASE("Skate1 ultrawide centres the original HUD", "[skate1]") {
  PPCRegister left{}, right{};
  right.f64 = 1280;
  REXCVAR_SET(skate1_ultrawide, true);
  REXCVAR_SET(skate1_aspect_ratio, 21.0 / 9.0);
  Skate1UltrawideConfigure();
  Skate1UltrawideHudOrthoHook(left, right);
  CHECK(std::abs(left.f64 + 200.0) < 1e-9);
  CHECK(std::abs(right.f64 - 1480.0) < 1e-9);
  auto quad = [](float half_width) {
    std::array<uint32_t, 24> data{};
    for (int i = 0; i < 6; ++i) {
      float x = (i == 0 || i == 1 || i == 5) ? -half_width : half_width;
      float y = (i == 0 || i == 4 || i == 5) ? 360.f : -360.f;
      data[4*i] = __builtin_bswap32(std::bit_cast<uint32_t>(x));
      data[4*i+1] = __builtin_bswap32(std::bit_cast<uint32_t>(y));
      data[4*i+2] = 0x3F;
      data[4*i+3] = 0xAB000000;
    }
    return data;
  };
  auto pause = quad(640);
  CHECK(Skate1WidenPauseOverlay(reinterpret_cast<uint8_t*>(pause.data())));
  CHECK(pause == quad(840));
  CHECK_FALSE(Skate1WidenPauseOverlay(reinterpret_cast<uint8_t*>(pause.data())));
  auto other = quad(640);
  other[21] = 0;
  auto before = other;
  CHECK_FALSE(Skate1WidenPauseOverlay(reinterpret_cast<uint8_t*>(other.data())));
  CHECK(other == before);
  REXCVAR_SET(skate1_ultrawide, false);
  REXCVAR_SET(skate1_aspect_ratio, 0.0);
  Skate1UltrawideConfigure();
}
