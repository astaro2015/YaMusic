#include "../src/Playback/AiPlaybackPolicy.h"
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
  std::cout << checks << " AI queue policy scenarios PASS\n";
}
