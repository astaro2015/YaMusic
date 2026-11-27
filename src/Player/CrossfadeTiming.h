#pragma once
#include <algorithm>
#include <cstdint>

namespace Playback {
class CrossfadeTiming {
public:
  enum class Action { Wait, Ramp, Finish, Timeout };
  static constexpr std::int64_t startupTimeoutMs = 10000;
  static constexpr std::int64_t recoveryTimeoutMs = 5000;
  void reset() { m_started = false; m_wasStalled = false; m_duration = m_elapsed = m_last = m_stalled = 0; }
  Action update(std::int64_t now, bool incomingAdvancing, bool outgoingEnded,
                int requestedMs, std::int64_t outgoingRemainingMs = -1) {
    if (requestedMs <= 0) return Action::Finish;
    if (!m_started) {
      if (!incomingAdvancing) return now >= startupTimeoutMs ? Action::Timeout : Action::Wait;
      m_started = true; m_last = now; m_duration = requestedMs;
      if (outgoingRemainingMs >= 0) m_duration = std::min(m_duration, outgoingRemainingMs);
    }
    const auto delta = now > m_last ? now - m_last : 0;
    m_last = std::max(m_last, now);
    m_duration = std::min(m_duration, static_cast<std::int64_t>(requestedMs));
    if (!incomingAdvancing) {
      m_wasStalled = true;
      m_stalled += std::min(delta, recoveryTimeoutMs - m_stalled);
      if (m_stalled >= recoveryTimeoutMs) return Action::Timeout;
      // Restore outgoing gain over time; do not promote a stalled decoder.
      m_elapsed -= std::min(m_elapsed, delta);
      return Action::Ramp;
    }
    if (outgoingEnded) return Action::Finish;
    // The first observation after a stall does not credit the stalled interval.
    if (m_wasStalled) { m_wasStalled = false; }
    else m_elapsed += std::min(delta, std::max(std::int64_t(0), m_duration - m_elapsed));
    return m_elapsed >= m_duration ? Action::Finish : Action::Ramp;
  }
  double progress() const { return m_duration > 0 ? std::clamp(double(m_elapsed)/double(m_duration), 0.0, 1.0) : 0.0; }
  bool waiting() const { return !m_started; }
private:
  bool m_started = false, m_wasStalled = false;
  std::int64_t m_duration = 0, m_elapsed = 0, m_last = 0, m_stalled = 0;
};
}
