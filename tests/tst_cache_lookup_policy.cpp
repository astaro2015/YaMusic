#include "../src/Playback/CacheLookupPolicy.h"
#include <cassert>
int main() {
  using A = Playback::CacheLookupDecision::Action;
  using Playback::cacheLookupDecision;
  const auto expect = [](bool intent, bool allowed, bool ready, int ms, A action, bool release) {
    const auto d = cacheLookupDecision(intent, allowed, ready, ms);
    assert(d.action == action && d.releaseSlot == release);
  };
  expect(true, true, false, 0, A::Wait, false);
  expect(true, true, false, 1999, A::Wait, false);
  expect(true, true, false, 2000, A::Stream, false);
  expect(true, true, true, 0, A::AcceptOrStream, true);
  expect(true, true, true, 2000, A::AcceptOrStream, true);
  // A new request, stop, pause, or changed quality invalidates old intent.
  expect(false, true, false, 5000, A::Wait, false);
  expect(false, true, true, 5000, A::Discard, true);
  expect(false, false, true, 0, A::Discard, true);
  expect(true, false, false, 2000, A::PolicyStop, false);
  expect(true, false, true, 0, A::PolicyStop, true);
  using Playback::waitForCrossfadeLookup;
  assert(waitForCrossfadeLookup(true, 0, true));
  assert(waitForCrossfadeLookup(true, 1999, true));
  assert(!waitForCrossfadeLookup(true, 2000, true));
  assert(!waitForCrossfadeLookup(true, 0, false));
  assert(!waitForCrossfadeLookup(false, 0, true));
}
