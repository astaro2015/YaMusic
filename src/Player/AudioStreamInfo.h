#pragma once
#include "LosslessFormat.h"
#include <string>
#include <algorithm>

namespace AudioStreamInfo {
using LosslessFormat::View;
using LosslessFormat::be;
struct Info { int rate=0, channels=0, bits=0; };
inline Info streamInfo(View v) {
  if (v.size()<38 || (static_cast<unsigned char>(v[0])&127)!=0 || be(v,1,3).value()!=34) return {};
  const auto x=be(v,14,8).value(); // STREAMINFO: 10 bytes before packed rate/channels/bits/samples
  const int rate=int(x>>44), channels=int((x>>41)&7)+1, bits=int((x>>36)&31)+1;
  if(rate<1 || rate>655350 || bits<4 || bits>32) return {};
  return {rate,channels,bits};
}
inline Info moovInfo(View moov) {
  using namespace LosslessFormat;
  Box b;
  while(next(moov,b)) {
    if(b.type!="trak") continue;
    auto mdia=child(b.payload,"mdia"), h=child(mdia,"hdlr");
    if(h.size()<12 || h.substr(8,4)!="soun") continue;
    auto s=child(child(child(mdia,"minf"),"stbl"),"stsd");
    if(s.size()<8 || be(s,4,4).value()!=1) continue;
    s.remove_prefix(8);
    Box entry;
    if(!next(s,entry) || entry.type!="fLaC" || entry.payload.size()<28 || be(entry.payload,8,2).value()!=0) continue;
    auto df=child(entry.payload.substr(28),"dfLa");
    if(df.size()<4 || be(df,0,4).value()!=0) continue;
    return streamInfo(df.substr(4));
  }
  return {};
}
// Reader returns exact bytes or a shorter string on failure. Skip mdat by offset;
// never copy the entire audio file just to find moov at the end.
template<class Read> Info inspect(Read read, uint64_t size, View codec) {
  auto h=read(0,static_cast<size_t>(std::min<uint64_t>(size,42)));
  if(codec=="flac" && h.size()>=4 && View(h).substr(0,4)=="fLaC") return streamInfo(View(h).substr(4));
  if(codec=="mp3") {
    uint64_t offset=0;
    if(h.size()>=10 && View(h).substr(0,3)=="ID3") {
      for(size_t i=6;i<10;++i) { auto c=static_cast<unsigned char>(h[i]); if(c&128) return {}; offset=(offset<<7)|c; }
      offset+=10; if(static_cast<unsigned char>(h[3])==4 && (static_cast<unsigned char>(h[5])&16)) offset+=10;
    }
    if(offset>size || size-offset<4) return {};
    h=read(offset,4); if(h.size()!=4) return {};
    auto x=be(h,0,4).value(); unsigned version=(x>>19)&3, r=(x>>10)&3, br=(x>>12)&15;
    if((x&0xffe00000)!=0xffe00000 || version==1 || ((x>>17)&3)!=1 || r==3 || br==0 || br==15) return {};
    constexpr int rates[]={44100,48000,32000};
    return {rates[r]/(version==3?1:version==2?2:4), ((x>>6)&3)==3?1:2, 0};
  }
  if(codec!="flac-mp4") return {};
  unsigned boxes=0;
  for(uint64_t p=0;size-p>=8 && boxes++<4096;) {
    h=read(p,8); if(h.size()!=8) return {};
    uint64_t n=be(h,0,4).value(), header=8; const auto type=h.substr(4,4);
    if(n==1) { if(size-p<16) return {}; h=read(p+8,8); if(h.size()!=8) return {}; n=be(h,0,8).value(); header=16; }
    else if(n==0) n=size-p;
    if(n<header || n>size-p) return {};
    if(type=="moov") {
      if(n-header>8*1024*1024) return {}; // bounded metadata allocation
      auto data=read(p+header,static_cast<size_t>(n-header));
      return data.size()==n-header ? moovInfo(data):Info{};
    }
    p+=n;
  }
  return {};
}
inline Info inspect(View data, View codec) {
  return inspect([data](uint64_t p,size_t n){return p<=data.size()?std::string(data.substr(static_cast<size_t>(p),n)):std::string{};},data.size(),codec);
}
}
