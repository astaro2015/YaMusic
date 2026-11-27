#include "../src/Player/CacheFormat.h"
#include "../src/Core/ListeningProgress.h"
#include <string>
#include <iostream>
int main() {
  int failures=0, count=0;
  auto check=[&](bool v){++count; if(!v){++failures; std::cerr<<"FAIL case "<<count<<'\n';}};
  using CacheFormat::valid;
  check(valid(std::string("\xff\xfb\x90\x64",4)+std::string(500,'\0'),"mp3"));
  check(!valid("<html>error</html>","mp3"));
  check(!valid("ID3","mp3"));
  check(!valid("fLaCtest","flac"));
  check(!valid(std::string("fLaC\x80\x00\x00\x22",8)+std::string(35,'\0'),"flac"));
  check(!valid(std::string("\xff\xfb\x90\x64",4),"mp3"));
  check(valid(std::string("\x66\x4c\x61\x43\x80\x00\x00\x22\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x0a\xc4\x42\xf0\x00\x00\x00\x64\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\xff\xf8\x00\x00\x00\x00",48),"flac"));
  check(!valid("garbage","flac-mp4"));
  check(!valid("garbage","aac"));
  check(!valid("garbage","opus"));
  check(!valid("garbage","unknown"));
  using ListeningProgress::credit;
  check(credit(1000,1200,200,true)==200);
  check(credit(-1,200,200,true)==0);
  check(credit(1000,1200,200,false)==0);
  check(credit(1000,90000,200,true)==0);
  check(credit(1000,0,200,true)==0);
  check(credit(1000,1000,200,true)==0);
  check(credit(1000,2000,6000,true)==0);
  check(credit(1000,2000,0,true)==0);
  std::cout << count-failures << '/' << count << " PASS\n";
  return failures?1:0;
}
