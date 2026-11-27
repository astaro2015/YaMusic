#pragma once
#include <cstdint>
#include <cstring>
#include <optional>
namespace NativeAudio {
// FFmpeg integer samples use full storage width, signed except U8.
inline int32_t widenInteger(const unsigned char *p,int width) noexcept {
    if(width==1)return (int32_t(*p)-128)*16777216;
    if(width==2){int16_t v;std::memcpy(&v,p,2);return int32_t(v)*65536;}
    int32_t v;std::memcpy(&v,p,4);return v;
}
struct LocalRange { int64_t first, count; }; // count=-1 means through EOF
inline std::optional<LocalRange> localRange(int rate,int64_t ms,int64_t start,int64_t end) noexcept {
    constexpr int64_t limit=24*60*60*75;
    if(rate<8000||rate>384000||ms<0||ms>86400000||start< -1||end< -1||start>=limit||end>limit)return {};
    if(start<0 && end>=0)return {};
    if(end>=0 && end<=start)return {};
    const int64_t first=(start<0?0:start*rate/75)+ms*rate/1000;
    if(first>=int64_t(86400)*rate)return {};
    const int64_t count=end<0?-1:end*rate/75-first;
    if(end>=0 && count<=0)return {};
    return LocalRange{first,count};
}
}
