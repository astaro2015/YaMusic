#pragma once
#include <cstddef>

namespace Crash {
// No allocations, locks, Qt or exceptions. The OS adapter translates EINTR
// to retry; all other errors/zero writes fail. Reject impossible byte counts.
struct EmergencyWriteResult { std::size_t count; bool retry; };
template<class Writer>
[[nodiscard]] bool writeEmergencyBytes(const char *data, std::size_t length, Writer writer) noexcept {
  std::size_t offset = 0;
  unsigned interruptions = 0;
  while (offset < length) {
    const auto result = writer(data + offset, length - offset);
    if (result.retry) {
      if (result.count != 0 || ++interruptions > 16) return false;
      continue;
    }
    if (!result.count || result.count > length - offset) return false;
    offset += result.count;
  }
  return true;
}
}
