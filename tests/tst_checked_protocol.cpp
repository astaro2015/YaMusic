#include "../src/Player/LosslessFormat.h"
#include "../src/Ynison/WebSocketFrame.h"
#include <cassert>
#include <iostream>
#include <random>
#include <string>
using namespace std::string_literals;
using WsFrame::Status;
std::string frame(unsigned a, uint64_t len, unsigned width=0, bool payload=false){
    std::string s(1,char(a));
    if(!width)s+=char(len);else {s+=char(width==2?126:127);for(unsigned i=width;i>0;--i)s+=char(len>>((i-1)*8));}
    if(payload)s.append(size_t(len),'x');return s;
}
int main(){
    using LosslessFormat::be;
    assert(!be("x",0,4));assert(!be("x",SIZE_MAX,1));assert(!be("x",0,SIZE_MAX));
    assert(!be("123456789",0,9));assert(!be("123",4,0));assert(be("123",3,0)==0);
    assert(be("\xff\xfe\xfd\xfc"s,0,4)==0xfffefdfcULL);
    assert(be(std::string(8,'\xff'),0,8)==UINT64_MAX);
    WsFrame::Frame f;
    for(auto len:{uint64_t(0x7fffffff),uint64_t(0x80000000),uint64_t(0xffffffff),UINT64_MAX, uint64_t(1)<<63}){
        assert(WsFrame::parse(frame(0x81,len,8),f)==Status::invalid);
    }
    assert(WsFrame::parse(frame(0x81,125,2),f)==Status::invalid);
    assert(WsFrame::parse(frame(0x81,65535,8),f)==Status::invalid);
    assert(WsFrame::parse(frame(0x81,WsFrame::maxMessage+1,8),f)==Status::invalid);
    assert(WsFrame::parse(frame(0x81,WsFrame::maxMessage,8,true),f)==Status::complete);
    assert(f.length==WsFrame::maxMessage&&f.offset==10&&f.fin&&f.opcode==1);
    assert(WsFrame::parse(frame(0x81,128),f)==Status::invalid); // server mask bit
    assert(WsFrame::parse(frame(0xc1,0),f)==Status::invalid); // RSV
    assert(WsFrame::parse(frame(0x83,0),f)==Status::invalid);
    assert(WsFrame::parse(frame(0x09,0),f)==Status::invalid); // fragmented control
    assert(WsFrame::parse(frame(0x89,126,2),f)==Status::invalid);
    for(unsigned len:{0,1,125,126,65535,65536}){
        auto x=frame(0x81,len,len<126?0:len<65536?2:8,true);
        for(size_t n=0;n<std::min<size_t>(x.size(),12);++n)assert(WsFrame::parse(std::string_view(x).substr(0,n),f)==Status::incomplete);
        assert(WsFrame::parse(x,f)==Status::complete&&f.length==len&&f.offset+len==x.size());
    }
    assert(WsFrame::parse(frame(0x00,1,0,true),f)==Status::complete);
    assert(!WsFrame::validSequence(0,0,f));assert(WsFrame::validSequence(1,WsFrame::maxMessage-1,f));assert(!WsFrame::validSequence(1,WsFrame::maxMessage,f));
    assert(WsFrame::parse(frame(0x81,0),f)==Status::complete);assert(!WsFrame::validSequence(1,0,f));
    assert(WsFrame::utf8("hello\xd0\xb0\xf0\x9f\x8e\xb5"));
    for(auto x:{"\xc0\x80","\xed\xa0\x80","\xf4\x90\x80\x80","\x80","\xe2\x82","\xf0\x80\x80\x80"})assert(!WsFrame::utf8(x));
    assert(WsFrame::validClose(""));assert(WsFrame::validClose("\x03\xe8"s));assert(!WsFrame::validClose("x"));assert(!WsFrame::validClose("\x03\xed"s));assert(!WsFrame::validClose("\x03\xe8\x80"s));
    // Actual production handshake validator; RFC 6455 example accept value.
    const std::string accept="s3pPLMBiTxaQ9kYGzzhZRbK+xOo=";
    const std::string base="HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: keep-alive, Upgrade\r\nSec-WebSocket-Accept: "+accept;
    const std::string offered="Bearer, v2, {\"device\":1,\"id\":2}";
    assert(WsFrame::validHandshake(base,accept,offered));
    assert(WsFrame::validHandshake(base+"\r\nSec-WebSocket-Protocol: v2",accept,offered));
    assert(WsFrame::validHandshake(base+"\r\nSec-WebSocket-Protocol: "+offered,accept,offered));
    assert(!WsFrame::validHandshake(base,"wrong",offered));
    assert(!WsFrame::validHandshake(base+"\r\nSec-WebSocket-Accept: "+accept,accept,offered));
    assert(!WsFrame::validHandshake(base+"\r\nSec-WebSocket-Extensions: deflate",accept,offered));
    assert(!WsFrame::validHandshake(base+"\r\nSec-WebSocket-Protocol: wrong",accept,offered));
    assert(!WsFrame::validHandshake(base+"\r\n Sec-WebSocket-Protocol: v2",accept,offered));
    assert(!WsFrame::validHandshake("HTTP/1.1 1010"+base.substr(12),accept,offered));
    assert(!WsFrame::validHandshake(base.substr(0,base.find("\r\nSec-WebSocket-Accept")),accept,offered));
    assert(!WsFrame::validHandshake(base+"\r\nX-Large: "+std::string(WsFrame::maxHeader,'x'),accept,offered));
    assert(WsFrame::validHandshake("HTTP/1.1 101\r\nuPgRaDe: WebSocket\r\nCONNECTION: Upgrade\r\nsec-websocket-accept: "+accept,accept,offered));
    std::mt19937 rng(182);for(int i=0;i<100000;++i){std::string x(rng()%300,'\0');for(auto &c:x)c=char(rng());auto result=WsFrame::parse(x,f);if(result==Status::complete){assert(f.offset<=x.size()&&f.length<=x.size()-f.offset&&f.length<=WsFrame::maxMessage);(void)WsFrame::validSequence(rng()%3,rng(),f);}(void)WsFrame::utf8(x);(void)WsFrame::validHandshake(x,accept,offered);(void)be(x,rng(),rng()%12);}
    std::cout<<"PASS checked length, 64-bit overflow, frame flags, fragmentation, UTF-8/close, handshake, 100000 malformed/random inputs\n";
}
