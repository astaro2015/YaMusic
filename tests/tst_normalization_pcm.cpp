#include "../src/Player/LoudnessNormalization.h"
#include <cmath>
#include <iostream>
int main() {
  int count=0, failed=0;
  for(const double level : {-8.,-10.,-14.,-22.}) {
    const double gain=Playback::normalizationGain(level,-1.0);
    double before=0, after=0;
    for(int i=0;i<48000;++i) {
      const auto x=0.8*std::sin(2*3.141592653589793*1000*i/48000.);
      before+=x*x; after+=(x*gain)*(x*gain);
    }
    const double measured=10*std::log10(after/before), expected=std::min(0.,-14.-level);
    ++count; if(std::abs(measured-expected)>1e-8) ++failed;
    std::cout << "level " << level << ": measured " << measured << " dB, expected " << expected << " dB\n";
  }
  std::cout<<count-failed<<'/'<<count<<" PASS\n";
  return failed?1:0;
}
