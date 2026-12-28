// skate1_intro_fx.cpp - Skate 1 QoL mid-asm hooks: skip intro logos, fisheye, bloom.
//
// Hook entries: config/skate1_functions.toml ([[midasm_hook]]).

#include <cstdint>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc.h>

REXCVAR_DEFINE_BOOL(skate1_skip_intro_logos, false, "Skate 1",
                    "Skip the EA HD bumper and Skate EA intro movies at boot");
REXCVAR_DEFINE_BOOL(skate1_fisheye, true, "Skate 1",
                    "Fisheye lens warp in the final post-process (off = flat image, "
                    "vignette and other grading kept)");
REXCVAR_DEFINE_BOOL(skate1_bloom, true, "Skate 1",
                    "Bloom post-process (off also skips the bloom render pass)");

namespace {
// Movie table indices (table at guest 0x8309E730, 0x14-byte entries, name at +4).
constexpr uint32_t kMovieEAHDBumper = 0;
constexpr uint32_t kMovieSkateEAIntro = 1;

// Post-fx flag bits passed in r4 to 0x827432E0.
constexpr uint32_t kPostFxBloom = 0x2;
constexpr uint32_t kPostFxFisheyeWarp = 0x8;
constexpr uint32_t kPostFxFrontEndPath = 0x10;
}  // namespace

// 0x824685C4: before `bl MoviePlayer::Play`. true -> goto 0x824685C8 (call skipped).
bool Skate1SkipIntroLogoHook(PPCRegister& r31) {
  if (!REXCVAR_GET(skate1_skip_intro_logos)) return false;
  const uint32_t movie = r31.u32;
  if (movie != kMovieEAHDBumper && movie != kMovieSkateEAIntro) return false;
  REXLOG_INFO("Skate 1 skipped startup movie {}", movie);
  return true;
}

// 0x82743320: before `mr r27, r4` in the post-process render function.
void Skate1PostFxFlagsHook(PPCRegister& r4) {
  uint32_t flags = r4.u32;
  // The front-end path is selected by flags == 0x10 exactly; leave it alone so
  // clearing bits can never turn a gameplay frame into that path.
  if (flags & kPostFxFrontEndPath) return;
  if (!REXCVAR_GET(skate1_bloom)) flags &= ~kPostFxBloom;
  if (!REXCVAR_GET(skate1_fisheye)) flags &= ~kPostFxFisheyeWarp;
  r4.u32 = flags;
}
