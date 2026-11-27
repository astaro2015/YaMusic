#include "../src/Player/LoudnessNormalization.h"
#include <cmath>
#include <limits>
#include <iostream>
int main() {
 using Playback::normalizationGain;
 int failed=0;
 auto check=[&](double v,double expected){ if(std::abs(v-expected)>1e-8) ++failed; };
 check(normalizationGain(-8,-0.2),std::pow(10.,-6./20));
 check(normalizationGain(-22,-5),1.0);
 check(normalizationGain(-14,1),std::pow(10.,-2./20));
 check(normalizationGain(-14,0),std::pow(10.,-1./20));
 check(normalizationGain(-70,-50),1.0);
 check(normalizationGain(100,0),1.0);
 check(normalizationGain(std::numeric_limits<double>::quiet_NaN(),0),1.0);
 check(normalizationGain(-14,std::numeric_limits<double>::infinity()),1.0);
 check(Playback::legacyNormalizationGain(-10,32768),std::pow(10.,-10./20));
 check(Playback::legacyNormalizationGain(5,32768),std::pow(10.,-2./20));
 check(Playback::legacyNormalizationGain(5,16384),1.0);
 check(Playback::legacyNormalizationGain(-10,0),1.0);
 using namespace Playback;
 auto require=[&](bool v){if(!v) ++failed;};
 require(NormalizationInfo{}.source == NormalizationSource::Missing);
 require(!NormalizationInfo{}.valid());
 require(r128Info(100,0).source == NormalizationSource::Invalid);
 require(r128Info(-22,-5).valid() && r128Info(-22,-5).gain == 1.0);
 require(r128Info(-8,-0.2).valid());
 check(gainDb(r128Info(-8,-0.2).gain),-6.0);
 require(legacyInfo(-5,0).source == NormalizationSource::Invalid);
 require(legacyInfo(-5,32768).valid());
 require(outputMatches(0.7 * r128Info(-8,-0.2).gain, static_cast<float>(0.7 * r128Info(-8,-0.2).gain)));
 require(!outputMatches(0.7 * r128Info(-8,-0.2).gain, 0.7));
 require(!outputMatches(0.0,std::numeric_limits<double>::quiet_NaN()));
 require(outputMatches(0.,0.));
 std::cout << (failed ? "FAIL" : "PASS") << " (24 cases)\n";
 return failed ? 1 : 0;
}
