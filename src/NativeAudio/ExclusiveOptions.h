#pragma once
#include <string_view>
namespace NativeAudio {
struct ExclusiveOptions {
    bool polling=false;
    int pcm=0; // 0 auto, 16, 24, 2432, 32
    int latency=0; // 0 driver default
    static constexpr bool validPcm(int n) { return n==0||n==16||n==24||n==2432||n==32; }
    static constexpr bool validLatency(int n) { return n==0||n==20||n==50||n==100||n==200; }
    constexpr bool valid() const { return validPcm(pcm)&&validLatency(latency); }
    constexpr bool acceptsFlac(int bits) const { return pcm==0 || (bits>0 && bits<=(pcm==2432?24:pcm)); }
};
}
