#pragma once
#include <cstdint>
#include <optional>
#include <limits>

namespace NativeAudio {
// Single owner for C handles, even if a future caller tries to copy/move them.
struct NonCopyable {
    NonCopyable() = default;
    NonCopyable(const NonCopyable&) = delete;
    NonCopyable& operator=(const NonCopyable&) = delete;
    NonCopyable(NonCopyable&&) = delete;
    NonCopyable& operator=(NonCopyable&&) = delete;
};
enum class Phase { Idle, Staging, PausedStaging, Paused, LaunchPending, Starting, Running, Draining, Error };
[[nodiscard]] constexpr bool preparing(Phase p) {
    return p==Phase::Staging || p==Phase::LaunchPending || p==Phase::Starting;
}
[[nodiscard]] constexpr bool acceptsEvents(Phase p) {
    return p==Phase::Starting || p==Phase::Running || p==Phase::Draining;
}
[[nodiscard]] constexpr Phase pausePhase(Phase p) {
    return p==Phase::Staging || p==Phase::PausedStaging ? Phase::PausedStaging : Phase::Paused;
}
[[nodiscard]] constexpr Phase stagingFinished(Phase p) {
    return p==Phase::Staging ? Phase::LaunchPending : p==Phase::PausedStaging ? Phase::Paused : p;
}
[[nodiscard]] constexpr Phase resumeStaging(Phase p) {
    return p==Phase::PausedStaging ? Phase::Staging : p;
}
// Absolute sample positions, relative to the stream start. Negative frame
// positions are permitted for decoder preroll; no signed subtraction overflow.
[[nodiscard]] constexpr std::optional<int> samplesToDrop(std::int64_t target, std::int64_t first, int count) {
    if(target<0 || count<0 || first>target) return std::nullopt;
    if(first<0 && target>std::numeric_limits<std::int64_t>::max()+first) return count;
    const auto distance=target-first;
    return distance>=count ? count : static_cast<int>(distance);
}
}
