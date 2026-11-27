#pragma once
#include "LosslessFormat.h"
#include "AudioStreamInfo.h"
namespace CacheFormat {
using LosslessFormat::View;
inline bool mp3(View v) {
  if (v.size() >= 10 && v.substr(0,3)=="ID3") {
    size_t n=0;
    for (size_t i=6;i<10;++i) { auto b=static_cast<unsigned char>(v[i]); if(b&128) return false; n=(n<<7)|b; }
    n+=10; if(static_cast<unsigned char>(v[3])==4 && (static_cast<unsigned char>(v[5])&16)) n+=10;
    if(n>v.size()) return false;
    v.remove_prefix(n);
  }
  if(v.size()<4) return false;
  auto h=LosslessFormat::be(v,0,4).value();
  const unsigned version=(h>>19)&3, rate=(h>>10)&3, br=(h>>12)&15;
  if((h&0xffe00000)!=0xffe00000 || version==1 || ((h>>17)&3)!=1 || br==0 || br==15 || rate==3)return false;
  constexpr unsigned rates[]={44100,48000,32000};
  constexpr unsigned mpeg1[]={0,32,40,48,56,64,80,96,112,128,160,192,224,256,320};
  constexpr unsigned mpeg2[]={0,8,16,24,32,40,48,56,64,80,96,112,128,144,160};
  const unsigned hz=rates[rate]/(version==3?1:version==2?2:4);
  const unsigned frame=(version==3?144000u:72000u)*(version==3?mpeg1[br]:mpeg2[br])/hz+((h>>9)&1);
  return frame>=4 && v.size()>=frame; // structural, not a decoding guarantee
}
inline bool flac(View v) {
  if(v.size()<42 || v.substr(0,4)!="fLaC" || !AudioStreamInfo::streamInfo(v.substr(4)).rate)return false;
  v.remove_prefix(4);
  for(unsigned blocks=0;blocks<4096;++blocks){
    if(v.size()<4)return false;
    const auto flags=static_cast<unsigned char>(v[0]);
    const auto len=LosslessFormat::be(v,1,3).value();
    if((flags&127)==127 || len>v.size()-4)return false;
    v.remove_prefix(4+static_cast<std::size_t>(len));
    if(flags&128)return v.size()>=6 && static_cast<unsigned char>(v[0])==255 && (static_cast<unsigned char>(v[1])&0xfe)==0xf8;
  }
  return false;
}
inline bool valid(View v, View codec) {
  if(codec=="mp3") return mp3(v);
  if(codec=="flac") return flac(v);
  if(codec=="flac-mp4") return LosslessFormat::mp4(v);
  if(codec=="opus") return v.size()>=36 && v.substr(0,4)=="OggS" && v.find("OpusHead")< 512;
  if(codec=="aac" || codec=="he-aac" || codec=="m4a") {
    if(v.size()>=7 && static_cast<unsigned char>(v[0])==255 && (static_cast<unsigned char>(v[1])&0xf6)==0xf0) return true;
    View moov; bool media=false; LosslessFormat::Box b;
    while(!v.empty()) { if(!LosslessFormat::next(v,b)) return false; if(b.type=="moov") moov=b.payload; if(b.type=="mdat"&&!b.payload.empty()) media=true; }
    while(!moov.empty()) { if(!LosslessFormat::next(moov,b)) return false; if(b.type!="trak") continue; auto mdia=LosslessFormat::child(b.payload,"mdia"); auto h=LosslessFormat::child(mdia,"hdlr"); if(h.size()<12||h.substr(8,4)!="soun") continue; auto s=LosslessFormat::child(LosslessFormat::child(LosslessFormat::child(mdia,"minf"),"stbl"),"stsd"); if(s.size()<8||LosslessFormat::be(s,4,4).value()!=1) continue; s.remove_prefix(8); if(LosslessFormat::next(s,b)&&b.type=="mp4a"&&b.payload.size()>=28&&media) return true; }
  }
  return false;
}
}
