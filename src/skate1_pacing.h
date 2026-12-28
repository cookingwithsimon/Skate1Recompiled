#pragma once

#include <chrono>
#include <cstdint>

namespace skate1 {
// Retain the cadence across small wake-up delays. After a stall, start a
// fresh interval so the limiter doesn't try to catch up with short frames.
using SwapClock = std::chrono::steady_clock;
constexpr auto NextFrameDeadline(SwapClock::time_point deadline, SwapClock::time_point now,
                                 SwapClock::duration period) {
  if (deadline == SwapClock::time_point{} || now - deadline >= period / 4) return now + period;
  return deadline + period;
}

// 119.88 Hz is also commonly advertised as 120 Hz.
constexpr bool CanUseHalfRate(double hz, bool vsync, int cap) {
  return vsync && hz >= 119.8 && hz <= 120.2 && cap == 0;
}

constexpr uint32_t PresentInterval(uint32_t interval, bool half_rate) {
  return half_rate && interval <= 1 ? 2 : interval;
}
}  // namespace skate1
