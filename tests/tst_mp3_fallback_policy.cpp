#include "../src/Yandex/Catalog/Mp3FallbackPolicy.h"
#ifdef NDEBUG
#error Assertions must be enabled for this test
#endif
#include <cassert>
#include <iostream>
int main() {
 using namespace Mp3FallbackPolicy;
 assert(canRequestMp3(true,true,200,0,true));
 assert(canRequestMp3(true,true,400,202,true));
 assert(canRequestMp3(true,true,404,203,true));
 assert(!canRequestMp3(false,true,200,0,true));
 assert(!canRequestMp3(true,false,200,0,true));
 assert(!canRequestMp3(true,true,200,0,false));
 assert(!canRequestMp3(true,true,200,1,true));
 for (int http : {0,301,401,403,429,500,503}) assert(!canRequestMp3(true,true,http,0,true));
 std::cout << "14 fallback policy checks PASS\n";
}
