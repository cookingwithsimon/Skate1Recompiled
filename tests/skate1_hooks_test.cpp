#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <rex/cvar.h>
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
  REXCVAR_SET(skate1_ultrawide, false);
  REXCVAR_SET(skate1_aspect_ratio, 0.0);
  Skate1UltrawideConfigure();
}
