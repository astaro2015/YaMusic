#pragma once
#include <cstdint>

namespace Playback {
// The worker slot is not released by a timeout or superseded intent; only
// actual worker completion authorizes retirement. No Qt dependency.
struct CacheLookupDecision {
  enum class Action { Wait, Discard, AcceptOrStream, Stream, PolicyStop };
  Action action;
  bool releaseSlot;
};
[[nodiscard]] constexpr CacheLookupDecision cacheLookupDecision(
    bool sameIntent, bool allowed, bool ready, std::int64_t elapsedMs) noexcept {
  using A = CacheLookupDecision::Action;
  if (!sameIntent) return {ready ? A::Discard : A::Wait, ready};
  if (!allowed) return {A::PolicyStop, ready};
  if (ready) return {A::AcceptOrStream, true};
  if (elapsedMs >= 2000) return {A::Stream, false};
  return {A::Wait, false};
}
// Do not defer the network once the fade window starts, even if a disk
// operation is still outstanding. Its slot remains occupied independently.
[[nodiscard]] constexpr bool waitForCrossfadeLookup(bool sameIntent,
    std::int64_t elapsedMs, bool beforeFade) noexcept {
  return sameIntent && beforeFade && elapsedMs < 2000;
}
}
