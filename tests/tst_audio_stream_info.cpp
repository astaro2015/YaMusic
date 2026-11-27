#include "../src/Player/AudioStreamInfo.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <random>
int main(int argc,char**argv) {
  using namespace AudioStreamInfo;
  std::string f(42,'\0'); f.replace(0,4,"fLaC"); f[7]=34;
  auto set=[&](int rate,int ch,int bits){uint64_t x=(uint64_t(rate)<<44)|(uint64_t(ch-1)<<41)|(uint64_t(bits-1)<<36);for(int i=0;i<8;i++) f[18+i]=char(x>>(56-8*i));};
  set(44100,2,16); auto a=inspect(f,"flac"); assert(a.rate==44100&&a.channels==2&&a.bits==16);
  set(96000,6,24); a=inspect(f,"flac"); assert(a.rate==96000&&a.channels==6&&a.bits==24);
  for(size_t n=0;n<42;++n) assert(inspect(View(f).substr(0,n),"flac").rate==0);
  assert(inspect(f,"mp3").rate==0);
  std::string m("\xff\xfb\x90\x00",4); a=inspect(m,"mp3"); assert(a.rate==44100&&a.channels==2&&a.bits==0);
  m[3]=char(0xc0); assert(inspect(m,"mp3").channels==1);
  std::mt19937 rng(42); for(int i=0;i<10000;++i){std::string v(rng()%512,'\0');for(auto&c:v)c=char(rng());for(auto codec:{"flac","flac-mp4","mp3"}) (void)inspect(v,codec);}
  if(argc>1){ // real audio file, expected values specified by caller
    if(argc!=6)return 2;
    std::ifstream in(argv[1],std::ios::binary); in.seekg(0,std::ios::end); auto len=in.tellg(); if(len<0)return 2;
    auto got=inspect([&](uint64_t p,size_t n){std::string b(n,'\0');in.clear();in.seekg(p);in.read(b.data(),n);b.resize(in.gcount());return b;},uint64_t(len),argv[2]);
    std::cout<<argv[1]<<": "<<got.rate<<" Hz, "<<got.channels<<" channels, "<<got.bits<<" bits\n";
    assert(got.rate==std::stoi(argv[3])&&got.channels==std::stoi(argv[4])&&got.bits==std::stoi(argv[5]));
  } else std::cout<<"PASS synthetic, truncation and 30000 malformed parser calls\n";
}
