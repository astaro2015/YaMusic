#pragma once
namespace Playback::AiSourcePolicy {
// Manual and Slopless matches are independent bits; official unknown (8),
// unlabelled (0), failure (-1) and arbitrary future codes must never block.
constexpr int enabledLegacy(int matches, bool slopless, bool manual) {
  return matches & ((slopless ? 1 : 0) | (manual ? 2 : 0));
}
constexpr bool officialKnown(int mark) { return mark == 1 || mark == 2 || mark == 4; }
constexpr bool officialBlocked(int mark, int mask) {
  return officialKnown(mark) && (mark & mask) != 0;
}
}
