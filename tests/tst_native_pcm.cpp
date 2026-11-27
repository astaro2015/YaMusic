#include "../src/NativeAudio/PcmRing.h"
#include "../src/NativeAudio/LocalPcm.h"
#include <cassert>
#include <array>
#include <iostream>
#include <thread>
#include <random>
#include <chrono>
using NativeAudio::PcmRing;
int main(){
  // Local decoder integer widening and exact CD-frame boundaries.
  for(int n=0;n<256;++n){const unsigned char value=static_cast<unsigned char>(n);assert(NativeAudio::widenInteger(&value,1)==(n-128)*16777216);}
  for(int n=-32768;n<=32767;++n){int16_t v=static_cast<int16_t>(n);assert(NativeAudio::widenInteger(reinterpret_cast<unsigned char*>(&v),2)==n*65536);}
  for(int32_t v:{INT32_MIN,INT32_MAX,-1,0,1})assert(NativeAudio::widenInteger(reinterpret_cast<unsigned char*>(&v),4)==v);
  for(int rate:{8000,44100,48000,96000,192000,384000}){
    const auto all=NativeAudio::localRange(rate,0,-1,-1);assert(all&&all->first==0&&all->count==-1);
    const auto range=NativeAudio::localRange(rate,137,76,151);assert(range&&range->first==int64_t(76)*rate/75+int64_t(137)*rate/1000);
    assert(range->first+range->count==int64_t(151)*rate/75);
    assert(!NativeAudio::localRange(rate,1001,76,151));
    assert(!NativeAudio::localRange(rate,0,151,76));
    assert(!NativeAudio::localRange(rate,0,-1,75));
    assert(!NativeAudio::localRange(rate,0,INT64_MAX,-1));
  }
  // B01: producer publishes final audio and EOF after a partial pull.
  { PcmRing ring(8,2); std::array<unsigned char,2> first{1,2}, last{3,4};
    std::array<unsigned char,4> output{}; std::atomic<bool> eof{false};
    assert(ring.push(first,1)==1);
    auto n=ring.pull(output,2); assert(n==1 && output[2]==0 && output[3]==0);
    assert(ring.push(last,1)==1); eof.store(true,std::memory_order_release);
    const bool ended=eof.load(std::memory_order_acquire);
    const auto gap=NativeAudio::classifyPull(2,*n,ended,ring.available());
    assert(gap.missingFrames==1 && !gap.complete);
    n=ring.pull(output,2); assert(n==1 && output[0]==3 && output[1]==4);
    const auto tail=NativeAudio::classifyPull(2,*n,ended,ring.available());
    assert(tail.missingFrames==0 && tail.complete);
    const auto empty=NativeAudio::classifyPull(2,0,true,0);
    assert(empty.missingFrames==0 && empty.complete);
    const auto live=NativeAudio::classifyPull(2,1,false,0);
    assert(live.missingFrames==1 && !live.complete);
    const auto full=NativeAudio::classifyPull(2,2,true,0);
    assert(full.missingFrames==0 && full.complete);
  }
  for(int rate:{8000,44100,48000,96000,192000,384000}) {
    const auto exclusive=NativeAudio::bufferPlan(rate,true), legacy=NativeAudio::bufferPlan(rate,false);
    assert(exclusive.capacityFrames==size_t(rate)*2 && exclusive.prefillFrames==size_t(rate));
    assert(legacy.capacityFrames==size_t(rate) && legacy.prefillFrames==size_t(rate/4));
    assert(exclusive.capacityFrames<=1048576);
  }
  for(int rate:{-1,0,7999,384001,INT32_MAX}){
    bool rejected=false;try{(void)NativeAudio::bufferPlan(rate,true);}catch(const std::invalid_argument&){rejected=true;}assert(rejected);
  }
  // Model a producer stall lasting 750 ms after the prefill. A full
  // one-second prefill delivers exact PCM through it, without zero padding.
  { const auto plan=NativeAudio::bufferPlan(44100,true); PcmRing ring(plan.capacityFrames,4);
    std::vector<unsigned char> original(plan.prefillFrames*4,0x71), output(33075*4);
    assert(ring.push(original,plan.prefillFrames)==plan.prefillFrames);
    assert(ring.pull(output,33075)==33075);
    assert(std::equal(output.begin(),output.end(),original.begin()));
    assert(ring.available()==11025);
  }
  std::array<unsigned char,3> bytes{};
  for(int32_t value:{0,256,-256,INT32_MIN,INT32_MAX & ~255}){
    assert(NativeAudio::pack24(value,bytes));
    uint32_t reconstructed=(uint32_t(bytes[0])<<8)|(uint32_t(bytes[1])<<16)|(uint32_t(bytes[2])<<24);
    assert(reconstructed==uint32_t(value));
  }
  std::mt19937 rng(193);for(int i=0;i<100000;++i){uint32_t value=rng()&0xffffff00U;assert(NativeAudio::pack24(int32_t(value),bytes));assert(value==((uint32_t(bytes[0])<<8)|(uint32_t(bytes[1])<<16)|(uint32_t(bytes[2])<<24)));}
  for(int v=-32768;v<=32767;++v){unsigned char dst[4]{};auto w=NativeAudio::widen16(int16_t(v));
    assert(NativeAudio::packExact(w,2,dst));assert((uint16_t(dst[0])|(uint16_t(dst[1])<<8))==uint16_t(v));
    assert(NativeAudio::packExact(w,3,dst));assert(dst[0]==0&&dst[1]==uint8_t(v)&&dst[2]==uint8_t(uint16_t(v)>>8));
    assert(NativeAudio::packExact(w,4,dst));assert(dst[0]==0&&dst[1]==0&&dst[2]==uint8_t(v)&&dst[3]==uint8_t(uint16_t(v)>>8));
  }
  unsigned char tmp[4]{};assert(!NativeAudio::packExact(1,3,tmp));assert(!NativeAudio::packExact(256,2,tmp));assert(NativeAudio::packExact(1,4,tmp));
  // Explicit 24-valid-bit / 32-bit container must never discard real bits.
  for(int32_t v:{INT32_MIN,-256,0,256,INT32_MAX & ~255}){
    assert(NativeAudio::packExactValid(v,4,24,tmp));
    assert(tmp[0]==0 && (uint32_t(tmp[1])<<8 | uint32_t(tmp[2])<<16 | uint32_t(tmp[3])<<24)==uint32_t(v));
  }
  assert(!NativeAudio::packExactValid(1,4,24,tmp));
  assert(!NativeAudio::packExactValid(-1,4,24,tmp));
  assert(!NativeAudio::packExactValid(0,3,32,tmp));
  assert(!NativeAudio::packExactValid(0,4,0,tmp));
  assert(NativeAudio::packExactValid(1,4,32,tmp));
  { PcmRing invalid(4,4); unsigned char tiny[3]={1,2,3};
    assert(!invalid.push(tiny,1)); assert(!invalid.pull(tiny,1));
    assert(!invalid.pull(tiny,SIZE_MAX)); assert(!invalid.push(tiny,SIZE_MAX));
    assert(!NativeAudio::pack24(0,std::span(tiny).first(2)));
    assert(!NativeAudio::packExact(0,4,tiny)); assert(tiny[0]==1&&tiny[2]==3);
    assert(invalid.available()==0&&invalid.consumed()==0); }
  PcmRing small(5,1); unsigned char a[]={1,2,3,4,5,6,7,8}, b[8]{};
  assert(small.push(a,8)==5);assert(small.pull(b,3)==3);assert(b[0]==1&&b[2]==3);
  assert(small.push(std::span(a).subspan(5),3)==3);assert(small.pull(b,8)==5);assert(b[0]==4&&b[4]==8&&b[5]==0&&b[7]==0);assert(small.available()==0&&small.consumed()==8);
  for(size_t width:{size_t(2),size_t(4),size_t(6),size_t(8)}){
    PcmRing ring(127,width);constexpr size_t frames=200000;std::vector<unsigned char> original(frames*width),actual(frames*width);
    for(auto &c:original)c=static_cast<unsigned char>(rng());
    std::thread producer([&](){size_t pos=0;while(pos<frames){auto n=ring.push(std::span(original).subspan(pos*width),std::min<size_t>(41,frames-pos)).value();pos+=n;if(!n)std::this_thread::yield();}});
    size_t pos=0;std::array<unsigned char,8*37> buf{};while(pos<frames){const size_t asked=std::min<size_t>(37,frames-pos);auto n=ring.pull(buf,asked).value();std::memcpy(actual.data()+pos*width,buf.data(),n*width);for(size_t i=n*width;i<asked*width;++i)assert(buf[i]==0);pos+=n;if(!n)std::this_thread::yield();}
    producer.join();assert(actual==original);assert(ring.consumed()==frames&&ring.available()==0);
  }
  std::cout<<"PASS 100005 PCM24 samples; all 65536 signed PCM16 values in 16/24/32-bit containers; narrowing refusal; ring wrap/underflow; 800000 concurrent frames, byte-for-byte unchanged\n";
}
