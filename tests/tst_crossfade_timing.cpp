#include "../src/Player/CrossfadeTiming.h"
#include <cassert>
#include <cmath>
#include <iostream>
int main() {
  using T = Playback::CrossfadeTiming; using A = T::Action;
  T t;
  assert(t.update(0,false,false,5000)==A::Wait && t.progress()==0);
  assert(t.update(2500,false,false,5000)==A::Wait && t.progress()==0);
  assert(t.update(3000,true,false,5000,2000)==A::Ramp && t.progress()==0);
  assert(t.update(4000,true,false,5000)==A::Ramp && t.progress()==0.5);
  assert(t.update(5000,true,false,5000)==A::Finish);
  t.reset(); assert(t.update(9999,false,false,3000)==A::Wait);
  assert(t.update(10000,false,false,3000)==A::Timeout);
  t.reset(); assert(t.update(500,false,true,3000)==A::Wait);
  assert(t.update(1000,true,true,3000)==A::Finish);
  t.reset(); assert(t.update(100,true,false,3000)==A::Ramp);
  assert(t.update(500,true,false,0)==A::Finish);
  t.reset(); assert(t.update(100,true,false,3000)==A::Ramp);
  assert(t.update(1100,true,false,500)==A::Finish);
  t.reset(); assert(t.update(100,true,false,3000,0)==A::Finish);
  t.reset(); assert(t.update(100,true,false,3000)==A::Ramp);
  assert(t.update(1300,true,false,3000)==A::Ramp && std::abs(t.progress()-0.4)<1e-12);
  assert(t.update(1250,true,false,3000)==A::Ramp && std::abs(t.progress()-0.4)<1e-12);
  t.reset(); assert(t.update(100,true,false,4000)==A::Ramp);
  assert(t.update(2100,true,false,4000)==A::Ramp && t.progress()==0.5);
  assert(t.update(2600,false,false,4000)==A::Ramp && t.progress()==0.375);
  assert(t.update(3100,true,false,4000)==A::Ramp && t.progress()==0.375);
  assert(t.update(3600,true,false,4000)==A::Ramp && t.progress()==0.5);
  assert(t.update(8100,false,true,4000)==A::Timeout);
  t.reset(); assert(t.update(100,true,false,4000)==A::Ramp);
  assert(t.update(200,false,true,4000)==A::Ramp);
  assert(t.update(300,true,true,4000)==A::Finish);
  t.reset(); assert(t.update(0,false,false,3000)==A::Wait && t.progress()==0);
  std::cout << "Timing and stall recovery assertions PASS\n";
}
