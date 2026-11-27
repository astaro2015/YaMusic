#include "../src/Crash/EmergencyWrite.h"
#include <cassert>
#include <cstring>
using Crash::EmergencyWriteResult;
using Crash::writeEmergencyBytes;
int main() {
  const char input[] = "abcdef";
  char out[6]{}; std::size_t offset = 0; int calls = 0;
  assert(writeEmergencyBytes(input, 6, [&](const char *p, std::size_t n) noexcept {
    ++calls;
    if (calls == 1 || calls == 3) return EmergencyWriteResult{0, true};
    const auto k = n > 2 ? 2 : n;
    std::memcpy(out + offset, p, k); offset += k;
    return EmergencyWriteResult{k, false};
  }));
  assert(offset == 6 && std::memcmp(input, out, 6) == 0 && calls == 5);
  calls = 0;
  assert(!writeEmergencyBytes(input, 6, [&](const char *, std::size_t) noexcept {
    ++calls; return EmergencyWriteResult{0, true};
  }));
  assert(calls == 17);
  assert(!writeEmergencyBytes(input, 6, [](const char *, std::size_t n) noexcept {return EmergencyWriteResult{n+1,false};}));
  assert(!writeEmergencyBytes(input, 6, [](const char *, std::size_t) noexcept {return EmergencyWriteResult{1,true};}));
  calls=0;
  assert(!writeEmergencyBytes(input, 6, [&](const char *, std::size_t) noexcept {return EmergencyWriteResult{++calls==1?2u:0u,false};}));
  assert(calls==2);
  assert(writeEmergencyBytes(nullptr, 0, [](const char *, std::size_t) noexcept {assert(false);return EmergencyWriteResult{0,false};}));
}
