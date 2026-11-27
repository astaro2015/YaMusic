#include "../src/Player/CacheFormat.h"
#include <array>
#include <iostream>
#include <random>
#include <string>
int main() {
    constexpr std::array<std::string_view,7> codecs{"mp3","flac","flac-mp4","aac","he-aac","m4a","opus"};
    std::mt19937 rng(0x594d3135u);
    const std::array<std::string,6> seeds{"fLaC", "ID3", "OggS", "\xff\xfb\x90\x64", "\xff\xf1", std::string("\x00\x00\x00\x08moov",8)};
    unsigned checks = 0;
    for (unsigned i=0;i<20000;++i) {
        std::string bytes(rng()%2049,'\0');
        for (auto &b: bytes) b=static_cast<char>(rng());
        const auto &seed=seeds[i%seeds.size()];
        if(i%2==0 && bytes.size()>=seed.size()) bytes.replace(0,seed.size(),seed);
        for(const auto codec:codecs) { volatile bool result=CacheFormat::valid(bytes,codec); (void)result; ++checks; }
    }
    for (const auto codec:codecs) if(CacheFormat::valid({},codec)) return 1;
    std::cout << "CacheFormat: " << checks << " deterministic malformed-input parser calls; empty cases rejected\n";
}
