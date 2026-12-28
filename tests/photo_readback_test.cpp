// Unit tests for src/skate1_photo_readback.h. No SDK or game files needed:
//   clang++ -std=c++20 -Wall -Wextra -Werror tests/photo_readback_test.cpp -o photo_test && ./photo_test

#include "../src/skate1_photo_readback.h"

#include <cstdio>

using namespace skate1::photo;

namespace {

int g_failures = 0;

#define CHECK(condition)                                               \
  do {                                                                 \
    if (!(condition)) {                                                \
      std::printf("FAILED %s:%d: %s\n", __func__, __LINE__, #condition); \
      ++g_failures;                                                    \
    }                                                                  \
  } while (0)

struct FakeSetting : ReadbackSetting {
  std::optional<int32_t> value = 0;
  bool writable = true;
  int gets = 0;
  int sets = 0;
  std::optional<int32_t> Get() override { ++gets; return value; }
  bool Set(int32_t v) override {
    ++sets;
    if (!writable) return false;
    value = v;
    return true;
  }
};

// A game that behaves like sub_8232C4F8: each frame it resolves the target and
// then runs the callback, which copies CPU memory and clears the request.
struct Game {
  FakeSetting setting;
  Controller controller{setting};
  Mode mode = Mode::kAuto;
  bool pending = false;
  int64_t now = 0;
  int frame = 0;
  int cpu_memory_frame = -1;  // last frame read back to the CPU
  int photo_frame = -1;       // frame the taken photo shows
  int photos = 0;
  int forced_frames = 0;

  void Frame(bool callback_runs = true) {
    ++frame;
    now += 16;
    if (setting.value == kPhotoResolveLength) {
      cpu_memory_frame = frame;
      ++forced_frames;
    }
    if (callback_runs && controller.BeforeCapture(mode, pending, now) == Action::kRunCapture) {
      if (pending) {
        photo_frame = cpu_memory_frame;
        ++photos;
        pending = false;
      }
      controller.AfterCapture(pending);
    }
    controller.Watchdog(now);
  }
  void Frames(int n) { while (n--) Frame(); }
};

void IdleNeverTouchesTheSetting() {
  Game g;
  g.Frames(1000);
  CHECK(g.setting.gets == 0 && g.setting.sets == 0);
  CHECK(g.forced_frames == 0 && g.controller.idle());
}

void PhotoShowsAFrameResolvedAfterTheRequest() {
  Game g;
  g.Frames(10);
  g.pending = true;
  g.Frames(1 + kHoldFrames);
  CHECK(g.photos == 1);
  CHECK(g.photo_frame == g.frame);
  CHECK(g.setting.value == 0);
  CHECK(g.forced_frames == kHoldFrames);
  CHECK(g.controller.idle());
  g.Frames(100);
  CHECK(g.photos == 1 && g.forced_frames == kHoldFrames);
}

void SecondPhotoIsNotTheFirstOne() {
  Game g;
  g.pending = true;
  g.Frames(10);
  const int first = g.photo_frame;
  g.Frames(50);
  g.pending = true;
  const int requested = g.frame;
  g.Frames(10);
  CHECK(g.photos == 2);
  CHECK(first > 0 && g.photo_frame > requested);
}

void RestoresANonZeroPriorValue() {
  Game g;
  g.setting.value = 4096;
  g.pending = true;
  g.Frame();
  CHECK(g.setting.value == kPhotoResolveLength);
  g.Frames(5);
  CHECK(g.photos == 1 && g.setting.value == 4096);
}

void AlreadyForcedByConfigIsLeftAlone() {
  Game g;
  g.setting.value = kPhotoResolveLength;
  g.pending = true;
  g.Frame();
  CHECK(g.photos == 1 && g.photo_frame == g.frame);
  CHECK(g.setting.sets == 0 && g.setting.value == kPhotoResolveLength);
}

void UserChangeDuringCaptureWins() {
  Game g;
  g.pending = true;
  g.Frame();
  g.setting.value = 1234;
  g.Frames(5);
  CHECK(g.photos == 1 && g.setting.value == 1234);
}

void CancelledRequestRestores() {
  Game g;
  g.pending = true;
  g.Frame();
  CHECK(g.controller.armed());
  g.pending = false;
  g.Frame();
  CHECK(g.setting.value == 0 && g.photos == 0 && g.controller.idle());
}

void WatchdogEndsACaptureWhoseCallbackStopped() {
  Game g;
  g.pending = true;
  g.Frame();
  CHECK(g.controller.armed());
  while (g.now < 16 + kArmTimeoutMs - 16) g.Frame(false);
  CHECK(g.controller.armed());
  g.Frame(false);
  g.Frame(false);
  CHECK(!g.controller.armed() && g.setting.value == 0);
  // The game still gets its photo instead of waiting forever, without re-arming.
  const int sets = g.setting.sets;
  g.Frame();
  CHECK(g.photos == 1 && g.setting.sets == sets);
  // The next request works normally again.
  g.Frame();
  g.pending = true;
  const int requested = g.frame;
  g.Frames(5);
  CHECK(g.photos == 2 && g.photo_frame > requested && g.setting.value == 0);
}

void HoldNeverOutlastsTheDeadline() {
  FakeSetting s;
  Controller c(s);
  CHECK(c.BeforeCapture(Mode::kAuto, true, 0) == Action::kHoldCapture);
  CHECK(c.BeforeCapture(Mode::kAuto, true, kArmTimeoutMs) == Action::kRunCapture);
  c.AfterCapture(false);
  CHECK(s.value == 0);
}

void MissingOrRejectedSettingDoesNotBlockPhotos() {
  Game missing;
  missing.setting.value = std::nullopt;
  missing.pending = true;
  missing.Frame();
  CHECK(missing.photos == 1 && missing.setting.sets == 0);

  Game rejected;
  rejected.setting.writable = false;
  rejected.pending = true;
  rejected.Frame();
  CHECK(rejected.photos == 1 && rejected.setting.value == 0);
  rejected.Frame();
  CHECK(rejected.controller.idle());
}

void OffNeverForcesAndReleasesIfSwitchedMidCapture() {
  Game g;
  g.mode = Mode::kOff;
  g.pending = true;
  g.Frame();
  CHECK(g.photos == 1 && g.setting.sets == 0);

  g.mode = Mode::kAuto;
  g.pending = true;
  g.Frame();
  CHECK(g.controller.armed());
  g.mode = Mode::kOff;
  g.Frame();
  CHECK(g.photos == 2 && g.setting.value == 0);
}

void AlwaysStaysOnUntilSwitchedBack() {
  Game g;
  g.mode = Mode::kAlways;
  g.Frames(1000);  // well past the timeout
  CHECK(g.setting.value == kPhotoResolveLength && g.setting.sets == 1);
  g.pending = true;
  g.Frame();
  CHECK(g.photos == 1 && g.photo_frame == g.frame);
  CHECK(g.setting.value == kPhotoResolveLength);
  g.mode = Mode::kAuto;
  g.Frame();
  CHECK(g.setting.value == 0 && g.controller.idle());
}

void AlwaysToAutoWithAPhotoPendingStillTakesIt() {
  Game g;
  g.mode = Mode::kAlways;
  g.Frames(5);
  g.mode = Mode::kAuto;
  g.pending = true;
  g.Frames(5);
  CHECK(g.photos == 1 && g.photo_frame > 5 && g.setting.value == 0);
}

void ShutdownRestoresAndStaysOff() {
  Game g;
  g.setting.value = 7;
  g.pending = true;
  g.Frame();
  g.controller.Shutdown();
  CHECK(g.setting.value == 7);
  g.mode = Mode::kAlways;
  g.Frames(5);
  CHECK(g.setting.value == 7);
}

}  // namespace

int main() {
  IdleNeverTouchesTheSetting();
  PhotoShowsAFrameResolvedAfterTheRequest();
  SecondPhotoIsNotTheFirstOne();
  RestoresANonZeroPriorValue();
  AlreadyForcedByConfigIsLeftAlone();
  UserChangeDuringCaptureWins();
  CancelledRequestRestores();
  WatchdogEndsACaptureWhoseCallbackStopped();
  HoldNeverOutlastsTheDeadline();
  MissingOrRejectedSettingDoesNotBlockPhotos();
  OffNeverForcesAndReleasesIfSwitchedMidCapture();
  AlwaysStaysOnUntilSwitchedBack();
  AlwaysToAutoWithAPhotoPendingStillTakesIt();
  ShutdownRestoresAndStaysOff();
  if (g_failures) return 1;
  std::puts("photo readback: all 14 tests passed");
  return 0;
}
