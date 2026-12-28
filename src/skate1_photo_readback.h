// skate1_photo_readback.h
//
// Capture-scoped photo readback: the decision logic, free of SDK types so
// tests/photo_readback_test.cpp can drive it directly. The guest hooks and the
// evidence for them are in skate1_photo_readback.cpp.

#pragma once

#include <cstdint>
#include <optional>

namespace skate1::photo {

// The 640x360, 32 bpp resolve target the game reads on the CPU. Tiled surfaces
// pad the height to a multiple of 32, so it is 384 rows in memory.
inline constexpr int32_t kPhotoResolveLength = 640 * 384 * 4;
static_assert(kPhotoResolveLength == 983040);

// Capture callbacks to hold back after arming. One is enough for every pass of
// a whole frame to be resolved with readback on; the second is margin.
inline constexpr int kHoldFrames = 2;

// Upper bound on how long a photo may keep readback forced.
inline constexpr int64_t kArmTimeoutMs = 3000;

enum class Mode : int {
  kAuto,    // force readback only while the game has a photo pending
  kAlways,  // force it all the time (the old workaround; costs GPU drains)
  kOff,     // never touch it (photos are black)
};

// The temporary SDK override is independent of the persistent readback setting.
class ReadbackSetting {
 public:
  virtual ~ReadbackSetting() = default;
  virtual std::optional<int32_t> Get() = 0;  // nullopt: setting not available
  virtual bool Set(int32_t value) = 0;
};

enum class Action {
  kRunCapture,   // call the game's capture callback now
  kHoldCapture,  // skip it this frame; the request stays pending in the game
};

// Not thread-safe; the caller serializes.
class Controller {
 public:
  explicit Controller(ReadbackSetting& setting) : setting_(setting) {}

  // Before the game's per-frame capture callback.
  Action BeforeCapture(Mode mode, bool pending, int64_t now_ms) {
    if (shut_down_) return Action::kRunCapture;
    if (mode == Mode::kAlways) {
      if (!armed_ && !gave_up_) gave_up_ = !Arm();
      permanent_ = armed_;
      return Action::kRunCapture;
    }
    if (permanent_) Release();  // left kAlways
    if (mode == Mode::kOff || !pending) {
      Release();
      gave_up_ = false;
      return Action::kRunCapture;
    }
    if (gave_up_) return Action::kRunCapture;
    if (!armed_) {
      // Already forced by the user's own config: CPU memory is always current.
      if (setting_.Get() == kPhotoResolveLength) return Action::kRunCapture;
      if (!Arm()) {
        gave_up_ = true;
        return Action::kRunCapture;
      }
      held_ = 0;
      deadline_ms_ = now_ms + kArmTimeoutMs;
    }
    if (held_ < kHoldFrames && now_ms < deadline_ms_) {
      ++held_;
      return Action::kHoldCapture;
    }
    return Action::kRunCapture;
  }

  // After the callback ran. The guest read is synchronous, so once the request
  // is no longer pending the pixels have been copied out.
  void AfterCapture(bool still_pending) {
    if (!permanent_ && !still_pending) Release();
  }

  // Once per frame from a point that also runs when the callback does not.
  // Returns true if it had to end a capture.
  bool Watchdog(int64_t now_ms) {
    if (!armed_ || permanent_ || now_ms < deadline_ms_) return false;
    Release();
    gave_up_ = true;  // until this request is gone
    return true;
  }

  // Puts the setting back for good.
  void Shutdown() {
    Release();
    shut_down_ = true;
  }

  bool armed() const { return armed_; }
  // Nothing to undo or remember: the hooks may skip the controller.
  bool idle() const { return !armed_ && !gave_up_; }

 private:
  bool Arm() {
    const std::optional<int32_t> current = setting_.Get();
    if (!current || !setting_.Set(kPhotoResolveLength)) return false;
    prior_ = *current;
    armed_ = true;
    return true;
  }

  void Release() {
    if (armed_) {
      // If somebody changed the setting meanwhile, their value stands.
      if (setting_.Get() == kPhotoResolveLength) setting_.Set(prior_);
    }
    armed_ = false;
    permanent_ = false;
  }

  ReadbackSetting& setting_;
  int32_t prior_ = 0;
  int held_ = 0;
  int64_t deadline_ms_ = 0;
  bool armed_ = false;
  bool permanent_ = false;
  bool gave_up_ = false;
  bool shut_down_ = false;
};

}  // namespace skate1::photo

// Call from Skate1App::OnPostSetup() / OnShutdown().
void Skate1InitializePhotoReadback();
void Skate1ShutdownPhotoReadback();
