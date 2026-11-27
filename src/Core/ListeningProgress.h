#pragma once
#include <cstdint>
namespace ListeningProgress {
inline std::int64_t credit(std::int64_t previous, std::int64_t current, std::int64_t wallMs, bool playing) {
  if (!playing || previous < 0 || current < previous || wallMs <= 0 || wallMs > 5000) return 0;
  const auto delta = current - previous;
  if (delta <= 0 || delta > wallMs + 250 || delta > 5000) return 0;
  return delta;
}
}
