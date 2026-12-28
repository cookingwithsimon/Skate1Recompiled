// skate1 - frame rate cap
//
// Skate ran at 30 FPS on the Xbox 360, but its frame pacing lets it present
// every vblank when a frame is quick enough, so with headroom (a single-pass
// scene, scene_msaa_off) it runs well above 30 and the game, the GPU
// emulation thread and the GPU all do up to twice the work per second. On a
// handheld that is heat and battery for nothing visible. frame_rate_cap
// sleeps the render thread in D3D Swap (sub_82CCBE98) until the cap's frame
// time has passed since the previous one.

#include <algorithm>
#include <array>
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

void RecordSwap() {
  using Clock = std::chrono::steady_clock;
  const auto now = Clock::now();
  thread_local auto start = now;
  thread_local auto previous = now;
  thread_local std::array<double, 2048> samples;
  thread_local size_t count = 0;
  if (now == previous) return;
  samples[count++] = std::chrono::duration<double, std::milli>(now - previous).count();
  previous = now;
  const double seconds = std::chrono::duration<double>(now - start).count();
  if (seconds < 5.0 && count < samples.size()) return;
  std::sort(samples.begin(), samples.begin() + count);
  REXLOG_INFO("Skate 1 swaps: n={} seconds={:.3f} fps={:.2f} median_ms={:.2f} "
              "p95_ms={:.2f} p99_ms={:.2f}", count, seconds, count / seconds,
              samples[count / 2], samples[(95 * count - 1) / 100],
              samples[(99 * count - 1) / 100]);
  count = 0;
  start = now;
}
}  // namespace

#ifdef SKATE1_PLAYTEST
void Skate1PlaytestFrame();
#endif

REX_HOOK_RAW(sub_82CCBE98) {
#ifdef SKATE1_PLAYTEST
  Skate1PlaytestFrame();
#endif
  const int32_t cap = REXCVAR_GET(frame_rate_cap);
  if (cap > 0) {
    thread_local SwapClock::time_point next_frame{};
    const auto period = std::chrono::duration_cast<SwapClock::duration>(
        std::chrono::duration<double>(1.0 / cap));
    if (next_frame > SwapClock::now()) WaitForFrame(next_frame);
    next_frame = skate1::NextFrameDeadline(next_frame, SwapClock::now(), period);
  }
  if (REXCVAR_GET(skate1_frame_stats)) RecordSwap();
  __imp__sub_82CCBE98(ctx, base);
}
