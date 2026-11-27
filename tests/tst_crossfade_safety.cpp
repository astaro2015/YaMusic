#include "../src/Player/CrossfadeCurve.h"
#include <cassert>
#include <iostream>
#include <limits>
int main() {
  using namespace Playback;
  int count=0;
  for(int i=0;i<=100;++i) {
    const auto g=crossfadeGains(i/100.0);
    for(double a: {0.1,0.5,1.0}) for(double b: {0.1,0.5,1.0}) {
      auto safe=limitOverlap({g.out*a,g.in*b});
      assert(safe.out>=0 && safe.in>=0 && safe.out+safe.in<=1.0+1e-12);
      assert(safe.out<=g.out*a+1e-12 && safe.in<=g.in*b+1e-12);
      ++count;
    }
  }
  auto start=limitOverlap(crossfadeGains(0)); auto end=limitOverlap(crossfadeGains(1));
  assert(start.out==1 && start.in==0 && std::abs(end.out)<1e-12 && end.in==1);
  assert(crossfadeGains(std::numeric_limits<double>::quiet_NaN()).out==1);
  std::cout << count << " overlap cases + endpoint and NaN checks PASS\n";
}
