#pragma once

#include <cstdint>

namespace skate1 {
// 119.88 Hz is also commonly advertised as 120 Hz.
constexpr bool CanUseHalfRate(double hz, bool vsync, int cap) {
  return vsync && hz >= 119.8 && hz <= 120.2 && cap == 0;
}

constexpr uint32_t PresentInterval(uint32_t interval, bool half_rate) {
  return half_rate && interval <= 1 ? 2 : interval;
}
}  // namespace skate1
