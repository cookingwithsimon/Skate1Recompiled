#pragma once

#include <chrono>
#include <cstdint>

namespace skate1 {
using SwapClock = std::chrono::steady_clock;

void RecordCameraUpdate();

// The game keeps the Pause (3) or Backpack (5) presence after returning
// to play. The camera continues updating at simulation rate while skating,
// even when stationary. Allow several missing ticks before pacing a menu.
constexpr int EffectiveFrameCap(int requested, uint32_t presence, SwapClock::duration camera_idle) {
  const bool menu = presence == 0 || presence == 3 || presence == 5;
  if (!menu || camera_idle < std::chrono::milliseconds(100)) return requested;
  return requested == 0 || requested > 30 ? 30 : requested;
}

// Retain the cadence across small wake-up delays. After a stall, start a
// fresh interval so the limiter doesn't try to catch up with short frames.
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
