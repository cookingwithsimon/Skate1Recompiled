// skate1 - frame rate cap
//
// Skate ran at 30 FPS on the Xbox 360, but its frame pacing lets it present
// every vblank when a frame is quick enough, so with headroom (a single-pass
// scene, scene_msaa_off) it runs well above 30 and the game, the GPU
// emulation thread and the GPU all do up to twice the work per second. On a
// handheld that is heat and battery for nothing visible. frame_rate_cap
// sleeps before the render loop takes its lock, or at Swap on other paths.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <thread>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>

#include "generated/default/skate1_init.h"
#include "skate1_pacing.h"
#ifdef SKATE1_NATIVE_GPU
#include "frame_capture.h"
#include "live_renderer.h"
#endif

REXCVAR_DEFINE_INT32(frame_rate_cap, 0, "Skate1",
                     "Maximum frames per second (0 = uncapped; Skate ran at 30 on the Xbox 360)")
    .range(0, 240)
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DEFINE_BOOL(skate1_frame_stats, false, "Skate1",
                    "Log guest swap intervals every five seconds");

namespace {
using skate1::SwapClock;

#if defined(_WIN32)
// An ordinary Windows sleep may land on the next 15.6 ms timer tick.
// Keep one dedicated, auto-reset timer per capped render thread.
class FrameTimer {
 public:
  FrameTimer() = default;
  FrameTimer(const FrameTimer&) = delete;
  FrameTimer& operator=(const FrameTimer&) = delete;
  ~FrameTimer() {
    if (timer_) CloseHandle(timer_);
  }

  bool Wait(SwapClock::duration duration) {
    using Ticks = std::chrono::duration<LONGLONG, std::ratio<1, 10000000>>;
    LARGE_INTEGER due{};
    due.QuadPart = -std::chrono::duration_cast<Ticks>(duration).count();
    if (due.QuadPart >= 0) return true;
    return timer_ && SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE) &&
           WaitForSingleObject(timer_, INFINITE) == WAIT_OBJECT_0;
  }

 private:
  HANDLE timer_ = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                         TIMER_MODIFY_STATE | SYNCHRONIZE);
};
#endif

void WaitForFrame(SwapClock::time_point deadline) {
  constexpr auto kSpin = std::chrono::microseconds(350);
  const auto wake = deadline - kSpin;
  if (SwapClock::now() < wake) {
#if defined(_WIN32)
    thread_local FrameTimer timer;
    if (!timer.Wait(wake - SwapClock::now()))
#endif
      std::this_thread::sleep_until(wake);
  }
  while (SwapClock::now() < deadline) {
#if defined(_WIN32)
    YieldProcessor();
#endif
  }
}

struct FrameLimiter {
  SwapClock::time_point deadline{};
  SwapClock::duration waited{};

  void WaitUntil(SwapClock::time_point target) {
    const auto start = SwapClock::now();
    if (target <= start) return;
    WaitForFrame(target);
    waited += SwapClock::now() - start;
  }

  void BeforeRender() {
    if (deadline == SwapClock::time_point{}) return;
    // Allow for variable render work. Swap corrects the remaining error
    // against the original deadline, so the two waits never compound.
    // On Windows, leave one 60 Hz refresh for the title movie and driver.
    // The Linux renderer needs a longer unlocked interval during loading.
#if defined(_WIN32)
    constexpr auto allowance = std::chrono::microseconds(16667);
#else
    constexpr auto allowance = std::chrono::milliseconds(6);
#endif
    WaitUntil(deadline - allowance);
  }

  void AtSwap(int32_t cap) {
    if (!cap) {
      deadline = {};
      return;
    }
    const auto period = std::chrono::duration_cast<SwapClock::duration>(
        std::chrono::duration<double>(1.0 / cap));
    WaitUntil(deadline);
    deadline = skate1::NextFrameDeadline(deadline, SwapClock::now(), period);
  }
};
thread_local FrameLimiter limiter;

std::atomic<bool> selection_pending{false};
std::atomic<uint32_t> player_presence{UINT32_MAX};
std::atomic<SwapClock::duration::rep> camera_tick{0};

void RecordSelection(double ms) {
  // Count the entire interval straddling the request, including time spent
  // waiting for the first new frame. Only publish a complete 30-frame window.
  thread_local std::array<double, 30> frames;
  thread_local size_t count = frames.size();
  if (selection_pending.exchange(false, std::memory_order_relaxed)) count = 0;
  if (count == frames.size()) return;
  frames[count++] = ms;
  if (count != frames.size()) return;
  REXLOG_INFO("Skate 1 selection: n={} max_ms={:.2f} over_50ms={} over_100ms={}",
              count, *std::max_element(frames.begin(), frames.end()),
              std::count_if(frames.begin(), frames.end(), [](double v) { return v >= 50; }),
              std::count_if(frames.begin(), frames.end(), [](double v) { return v >= 100; }));
}

void RecordSwap(SwapClock::time_point now, SwapClock::duration last_swap,
                SwapClock::duration waited) {
  using Millis = std::chrono::duration<double, std::milli>;
  thread_local auto start = now;
  thread_local auto previous = now;
  thread_local std::array<double, 2048> samples;
  thread_local size_t count = 0;
  if (now == previous) return;
  const auto interval = now - previous;
  samples[count++] = Millis(interval).count();
  RecordSelection(samples[count - 1]);
  if (interval >= std::chrono::milliseconds(50)) {
    REXLOG_INFO("Skate 1 long frame: ms={:.2f} previous_swap_ms={:.2f} "
                "between_swaps_ms={:.2f} limiter_ms={:.2f}",
                Millis(interval).count(), Millis(last_swap).count(),
                Millis(interval - waited - last_swap).count(), Millis(waited).count());
  }
  previous = now;
  const double seconds = std::chrono::duration<double>(now - start).count();
  if (seconds < 5.0 && count < samples.size()) return;
  std::sort(samples.begin(), samples.begin() + count);
  const auto end = samples.begin() + count;
  REXLOG_INFO("Skate 1 swaps: n={} seconds={:.3f} fps={:.2f} median_ms={:.2f} "
              "p95_ms={:.2f} p99_ms={:.2f} max_ms={:.2f} over_50ms={} over_100ms={}",
              count, seconds, count / seconds,
              samples[count / 2], samples[(95 * count - 1) / 100],
              samples[(99 * count - 1) / 100], samples[count - 1],
              end - std::lower_bound(samples.begin(), end, 50.0),
              end - std::lower_bound(samples.begin(), end, 100.0));
  count = 0;
  start = now;
}
}  // namespace

#ifdef SKATE1_PLAYTEST
void Skate1PlaytestFrame();
#endif

// The small-block pool shares one critical section between loading and
// rendering. During city setup the short alloc/free calls can otherwise
// hand off a kernel event for every block. Use the guest's smallest
// nonzero spin budget before its normal blocking wait.
REX_HOOK_RAW(sub_82BA4100) {
  const uint32_t pool = ctx.r3.u32;
  __imp__sub_82BA4100(ctx, base);
  constexpr uint32_t kPoolLock = 168;
  constexpr uint32_t kSpinByteOffset = 1;  // X_DISPATCH_HEADER.absolute
  REX_STORE_U8(pool + kPoolLock + kSpinByteOffset, 1);  // 256 attempts
}

void skate1::RecordCameraUpdate() {
  camera_tick.store(SwapClock::now().time_since_epoch().count(), std::memory_order_relaxed);
}

// The presence worker sets context 0x8001 to 0 when player one opens
// skater selection. Repeated Start presses during loading don't count.
REX_HOOK_RAW(sub_82DF7DE8) {
  if (ctx.r3.u32 == 0 && ctx.r4.u32 == 0x8001) {
    // The worker may resend the same presence after loading a save.
    const auto previous = player_presence.exchange(ctx.r5.u32, std::memory_order_relaxed);
    if (previous == 0xD && ctx.r5.u32 == 0 && REXCVAR_GET(skate1_frame_stats))
      selection_pending.store(true, std::memory_order_relaxed);
  }
  __imp__sub_82DF7DE8(ctx, base);
}

// In sub_82BB9490 the render thread reads its frame timer here, takes
// the same critical section as the main thread at 82BB9568, then calls
// Swap while still holding it. Sleeping inside that section can starve
// loading. Only the timer call in that loop can wait ahead of Swap.
REX_HOOK_RAW(sub_82AF62A0) {
  if (ctx.lr == 0x82BB9514) limiter.BeforeRender();
  __imp__sub_82AF62A0(ctx, base);
}

REX_HOOK_RAW(sub_82CCBE98) {
#ifdef SKATE1_PLAYTEST
  Skate1PlaytestFrame();
#endif
  const bool stats = REXCVAR_GET(skate1_frame_stats);
  const auto last_camera = SwapClock::duration(camera_tick.load(std::memory_order_relaxed));
  limiter.AtSwap(skate1::EffectiveFrameCap(
      REXCVAR_GET(frame_rate_cap), player_presence.load(std::memory_order_relaxed),
      SwapClock::now().time_since_epoch() - last_camera));
  thread_local SwapClock::duration last_swap{};
  if (stats) RecordSwap(SwapClock::now(), last_swap, limiter.waited);
  limiter.waited = {};
  const auto before_swap = stats ? SwapClock::now() : SwapClock::time_point{};
#ifdef SKATE1_NATIVE_GPU
  FrameCaptureOnSwap(ctx, base);
  LiveRendererOnSwap(base);
#endif
  __imp__sub_82CCBE98(ctx, base);
  if (stats) last_swap = SwapClock::now() - before_swap;
}
