#pragma once
#include <cstdint>
#include <span>
#include <optional>
#include <algorithm>
#include <iterator>
namespace NativeAudio {
// WAVEFORMATEX and WAVEFORMATEXTENSIBLE byte layout (little endian).
// No unaligned struct access or assumptions about compiler packing.
struct WasapiFormat {
    int rate, channels, container, valid, tag;
    [[nodiscard]] constexpr bool compatible(int r,int ch,int bits,bool floating) const {
        return rate==r && channels==ch && tag==(floating?3:1) && valid>=bits;
    }
};
[[nodiscard]] inline std::optional<WasapiFormat> parseWasapiFormat(std::span<const unsigned char> raw) {
    if(raw.size()<16)return std::nullopt;
    const auto u16=[&](size_t i){return unsigned(raw[i])|(unsigned(raw[i+1])<<8);};
    const auto u32=[&](size_t i){return uint32_t(u16(i))|(uint32_t(u16(i+2))<<16);};
    unsigned tag=u16(0), ch=u16(2), rate=u32(4), container=u16(14), valid=container;
    if(tag==0xfffe){
        if(raw.size()<40||u16(16)<22)return std::nullopt;
        constexpr unsigned char tail[]={0,0,0x10,0,0x80,0,0,0xaa,0,0x38,0x9b,0x71};
        if(!std::equal(std::begin(tail),std::end(tail),raw.begin()+28))return std::nullopt;
        tag=u32(24);valid=u16(18);
    }
    if((tag!=1&&tag!=3)||rate<8000||rate>384000||ch<1||ch>8||
       (container!=16&&container!=24&&container!=32)||valid<1||valid>container||
       (tag==3&&(container!=32||valid!=32))||u16(12)!=ch*container/8||u32(8)!=rate*ch*container/8)return std::nullopt;
    return WasapiFormat{int(rate),int(ch),int(container),int(valid),int(tag)};
}
}
