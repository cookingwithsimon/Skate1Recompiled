// Drives the real hooks in src/skate1_photo_readback.cpp and the real
// rex::cvar registry, with stand-ins for the original guest functions. Compile
// with the skate1 target's flags and include paths and link rexruntime, spdlog
// and fmt; do not link the generated code or skate1_photo_readback.cpp itself.

#include "../src/skate1_photo_readback.cpp"

#include <cstdio>
#include <memory>
#include <vector>

// The GPU plugin defines this one in the game.
REXCVAR_DEFINE_INT32(readback_resolve_force_length, 0, "GPU", "test stand-in")
    .range(0, 16 * 1024 * 1024)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace {
constexpr uint32_t kObject = 0x1000;
int g_captures = 0;
int g_frame_ends = 0;
std::string g_length_at_capture;
std::string Length() { return std::to_string(rex::system::CaptureResolveLength()); }
bool SetMode(const char* mode) { return rex::cvar::SetFlagByName("skate1_photo_readback", mode); }
}  // namespace

// Original callback: clears the requests unless a movie is being recorded.
REX_EXTERN(__imp__sub_8232C4F8) {
  const uint32_t object = ctx.r3.u32;
  ++g_captures;
  g_length_at_capture = Length();
  if (!REX_LOAD_U32(object + 20)) base[object + 113] = base[object + 114] = 0;
}
REX_EXTERN(__imp__sub_8274AD78) { ++g_frame_ends; }

#define CHECK(condition)                                          \
  do {                                                            \
    if (!(condition)) {                                           \
      std::printf("FAILED line %d: %s\n", __LINE__, #condition); \
      ++failures;                                                 \
    }                                                             \
  } while (0)

int main() {
  int failures = 0;
  std::vector<uint8_t> memory(0x2000);
  uint8_t* base = memory.data();
  uint8_t* object = base + kObject;
  auto ctx = std::make_unique<PPCContext>();
  const auto frame = [&] {
    ctx->r3.u64 = kObject;
    sub_8232C4F8(*ctx, base);
    sub_8274AD78(*ctx, base);
  };
  object[156] = 1;
  Skate1InitializePhotoReadback();

  for (int i = 0; i < 100; ++i) frame();
  CHECK(g_captures == 100 && g_frame_ends == 100 && Length() == "0");

  for (const int request : {113, 114}) {
    g_captures = 0;
    object[request] = 1;
    frame();
    CHECK(g_captures == 0 && Length() == "983040");
    CHECK(rex::cvar::GetFlagByName("readback_resolve_force_length") == "0");
    frame();
    CHECK(g_captures == 0 && object[request] == 1);
    frame();
    CHECK(g_captures == 1 && g_length_at_capture == "983040");
    CHECK(object[request] == 0 && Length() == "0");
  }

  // Recording a movie: the callback must not be held back.
  g_captures = 0;
  object[23] = 1;
  object[113] = 1;
  frame();
  CHECK(g_captures == 1 && Length() == "0");
  object[23] = object[113] = 0;

  CHECK(!SetMode("bogus"));
  CHECK(SetMode("always"));
  frame();
  CHECK(Length() == "983040");
  CHECK(SetMode("auto"));
  frame();
  CHECK(Length() == "0");

  CHECK(SetMode("off"));
  g_captures = 0;
  object[113] = 1;
  frame();
  CHECK(g_captures == 1 && g_length_at_capture == "0");

  CHECK(SetMode("auto"));
  object[113] = 1;
  frame();
  CHECK(Length() == "983040");
  Skate1ShutdownPhotoReadback();
  CHECK(Length() == "0");

  if (failures) return 1;
  std::puts("photo hooks: passed");
  return 0;
}
