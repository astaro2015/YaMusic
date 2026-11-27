#include "../src/Player/LosslessFormat.h"
#include <string>
#include <iostream>
using namespace std::string_literals;
static std::string u32(unsigned n) { std::string s(4,'\0'); for(int i=3;i>=0;--i){s[i]=static_cast<char>(n&255);n>>=8;} return s; }
static std::string box(const std::string &type,const std::string &payload) { return u32(static_cast<unsigned>(payload.size()+8))+type+payload; }
static std::string track(const std::string &codec, bool config=true) {
  auto entry=box(codec,std::string(28,'\0')+(config?box("dfLa",std::string(4,'\0')):""));
  auto stsd=box("stsd",u32(0)+u32(1)+entry);
  return box("trak",box("mdia",box("hdlr",std::string(8,'\0')+"soun")+box("minf",box("stbl",stsd))));
}
int main() {
  auto head=box("ftyp","isom"), media=box("mdat","audio fLaC fake marker");
  auto flac=box("moov",track("fLaC")), aac=box("moov",track("mp4a"));
  struct Case { const char *name; std::string file; bool expected; };
  Case tests[]={{"moov first",head+flac+media,true},{"moov last",head+media+flac,true},
   {"aac false marker",head+aac+media,false},{"encrypted",head+box("moov",track("enca"))+media,false},
   {"missing config",head+box("moov",track("fLaC",false))+media,false},
   {"missing media",head+flac,false},{"mixed audio",head+box("moov",track("fLaC")+track("mp4a"))+media,false},
   {"truncated",(head+flac+media).substr(0,(head+flac+media).size()-1),false},
   {"raw flac", "fLaC",false},{"empty","",false}};
  for(const auto &t:tests){ if(LosslessFormat::mp4(t.file)!=t.expected){std::cerr<<"FAIL "<<t.name<<'\n';return 1;} std::cout<<"PASS "<<t.name<<'\n'; }
  return 0;
}
