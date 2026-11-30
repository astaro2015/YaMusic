#include "../src/NativeAudio/ExclusiveOptions.h"
#include "../src/NativeAudio/WasapiFormat.h"
#include "../src/NativeAudio/NativeProtocol.h"
#include <cassert>
#include <array>
#include <iostream>
int main(){
 using namespace NativeAudio;
 for(int pcm:{0,16,24,2432,32})for(int latency:{0,20,50,100,200})for(bool poll:{false,true}){
    ExclusiveOptions o{poll,pcm,latency};assert(o.valid());assert(o.acceptsFlac(16));
    assert(o.acceptsFlac(24)==(pcm!=16));assert(o.acceptsFlac(32)==(pcm==0||pcm==32));
 }
 assert((!ExclusiveOptions{true,20,100}.valid()));assert((!ExclusiveOptions{true,24,-1}.valid()));
 assert((!ExclusiveOptions{true,24,100}.acceptsFlac(0)));
 // 44100 / stereo / 24 valid bits in a 32-bit container
 std::array<unsigned char,40> wave={0xfe,0xff,2,0,0x44,0xac,0,0,0x20,0x62,5,0,8,0,32,0,22,0,24,0,3,0,0,0,1,0,0,0,0,0,0x10,0,0x80,0,0,0xaa,0,0x38,0x9b,0x71};
 auto fmt=parseWasapiFormat(wave);assert(fmt&&fmt->rate==44100&&fmt->container==32&&fmt->valid==24);
 assert(fmt->compatible(44100,2,24,false));assert(!fmt->compatible(48000,2,24,false));assert(!fmt->compatible(44100,2,32,false));assert(!fmt->compatible(44100,2,24,true));
 for(size_t n=0;n<40;++n)assert(!parseWasapiFormat(std::span(wave).first(n)));
 auto bad=wave;bad[12]=4;assert(!parseWasapiFormat(bad));bad=wave;bad[18]=33;assert(!parseWasapiFormat(bad));bad=wave;bad[39]=0;assert(!parseWasapiFormat(bad));
 std::array<unsigned char,16> pcm={1,0,2,0,0x80,0xbb,0,0,0,0xee,2,0,4,0,16,0};
 auto f=parseWasapiFormat(pcm);assert(f&&f->compatible(48000,2,16,false));
 using Protocol::reportedWasapiFormat;
 assert(reportedWasapiFormat(40,44100,2,32,24,1,44100,2,24,"integer"));
 assert(!reportedWasapiFormat(-1,44100,2,32,24,1,44100,2,24,"integer"));
 assert(!reportedWasapiFormat(40,48000,2,32,24,1,44100,2,24,"integer"));
 assert(!reportedWasapiFormat(40,44100,2,32,23,1,44100,2,24,"integer"));
 assert(!reportedWasapiFormat(40,44100,2,32,24.5,1,44100,2,24,"integer"));
 assert(!reportedWasapiFormat(40,44100,2,32,32,3,44100,2,24,"integer"));
 assert(reportedWasapiFormat(40,44100,2,32,32,3,44100,2,32,"float"));
 for(bool running:{false,true})for(bool exact:{false,true})for(bool progressed:{false,true})for(bool underrun:{false,true})
    assert(Protocol::bitPerfectCandidate(running,exact,progressed,underrun)==(running&&exact&&progressed&&!underrun));
 for(bool hardware:{false,true})for(bool muted:{false,true})for(float level:{0.f,0.25f,1.f,-1.f,2.f})
    assert(Protocol::nativeVolumeAllowed(hardware,level,muted)==(!muted&&level>=0&&level<=1&&(hardware||level==1.f)));
 assert(!Protocol::nativeVolumeAllowed(true,NAN,false));
 std::cout<<"Exclusive options and WAVEFORMAT validation PASS\n";
}
