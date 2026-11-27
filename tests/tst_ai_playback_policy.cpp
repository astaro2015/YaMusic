#include "../src/Playback/AiPlaybackPolicy.h"
#include "../src/Playback/AiSourcePolicy.h"
#include <cstdlib>
#include <iostream>
#include <vector>
using Playback::findAllowed;
static int checks = 0;
static void check(bool ok, const char *name) {
  ++checks;
  if (!ok) { std::cerr << "FAIL: " << name << '\n'; std::exit(1); }
}
int main() {
  std::vector<int> rejected;
  auto scan = [&](const std::vector<bool> &allowed, int start, int direction, bool wrap) {
    rejected.clear();
    return findAllowed(int(allowed.size()), start, direction, wrap,
        [&](int i){ return allowed.at(i); }, [&](int i){ rejected.push_back(i); });
  };
  check(scan({},0,1,false) == -1 && rejected.empty(), "empty queue");
  check(scan({true,false},0,1,false) == 0 && rejected.empty(), "allowed first");
  check(scan({false,false,true},0,1,false) == 2 && rejected == std::vector<int>({0,1}), "skip before playback");
  check(scan(std::vector<bool>(100,false),0,1,false) == -1 && rejected.size()==100, "never relax after 30");
  check(scan({false,false,false},1,1,true) == -1 && rejected == std::vector<int>({1,2,0}), "repeat all bounded");
  check(scan({true,false,false},2,1,true) == 0 && rejected == std::vector<int>({2}), "wrap forward");
  check(scan({true,false,false},2,-1,false) == 0 && rejected == std::vector<int>({2,1}), "previous skips blocked");
  check(scan({false,false,true},-1,-1,true) == 2 && rejected.empty(), "wrap previous");
  check(scan({true},1,1,false) == -1 && rejected.empty(), "normal end");
  check(scan({true},0,0,false) == -1 && rejected.empty(), "invalid direction");
  check(scan({false,true,false},1,1,true) == 1 && rejected.empty(), "repeat allowed single");
  for (int n=1; n<=9; ++n) {
    for (unsigned mask=0; mask<(1u<<n); ++mask) {
      std::vector<bool> flags(n);
      for (int j=0; j<n; ++j) flags[j]=(mask>>j)&1u;
      for (int start=-1; start<=n; ++start) for (int dir : {-1,1}) for (bool wrap : {false,true}) {
        std::vector<int> expectedRejects;
        int expected=-1;
        int j=start;
        if (wrap && j<0) j=n-1;
        if (wrap && j>=n) j=0;
        for (int visited=0; visited<n && j>=0 && j<n; ++visited) {
          if (flags[j]) { expected=j; break; }
          expectedRejects.push_back(j);
          j+=dir;
          if (wrap) j=(j+n)%n;
        }
        check(scan(flags,start,dir,wrap)==expected && rejected==expectedRejects, "exhaustive queue mask");
      }
    }
  }
  for (int mark=-1; mark<=16; ++mark)
    check(Playback::AiSourcePolicy::officialKnown(mark) == (mark == 1 || mark == 2 || mark == 4), "known badge category");
  for (int mask=0; mask<8; ++mask) {
    for (int mark=-1; mark<=16; ++mark) {
      const bool expected = (mark == 1 || mark == 2 || mark == 4) && (mask & mark);
      check(Playback::AiSourcePolicy::officialBlocked(mark, mask) == expected, "official category exact whitelist");
    }
  }
  for (int match=0; match<4; ++match) for (bool slopless : {false,true}) for (bool manual : {false,true})
    check(Playback::AiSourcePolicy::enabledLegacy(match, slopless, manual) ==
      ((slopless && (match & 1) ? 1 : 0) | (manual && (match & 2) ? 2 : 0)), "independent source bits");
  std::cout << checks << " AI queue policy scenarios PASS\n";
}
