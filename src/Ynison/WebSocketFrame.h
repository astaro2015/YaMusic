#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>
namespace WsFrame {
inline constexpr size_t maxMessage=4*1024*1024, maxHeader=16*1024;
enum class Status { incomplete, invalid, complete };
struct Frame { size_t offset=0, length=0; unsigned opcode=0; bool fin=false; };
[[nodiscard]] inline Status parse(std::string_view s, Frame &f) {
    f={}; if(s.size()<2)return Status::incomplete;
    const auto a=static_cast<unsigned char>(s[0]), b=static_cast<unsigned char>(s[1]);
    const unsigned op=a&15; const bool fin=(a&128)!=0;
    if((a&112)||(b&128)||!(op==0||op==1||op==2||op==8||op==9||op==10))return Status::invalid;
    uint64_t len=b&127; size_t off=2;
    if(op>=8&&(!fin||len>125))return Status::invalid;
    if(len>=126){const size_t n=len==126?2:8; if(s.size()-off<n)return Status::incomplete;
        len=0; for(size_t i=0;i<n;++i)len=(len<<8)|static_cast<unsigned char>(s[off+i]);
        if((n==2&&len<126)||(n==8&&len<65536))return Status::invalid;
        off+=n;
    }
    if(len>maxMessage)return Status::invalid;
    if(len>s.size()-off)return Status::incomplete;
    f={off,static_cast<size_t>(len),op,fin};return Status::complete;
}
[[nodiscard]] inline bool utf8(std::string_view s){
    for(size_t i=0;i<s.size();){unsigned a=static_cast<unsigned char>(s[i++]); if(a<128)continue;
        unsigned n=0, cp=0,min=0;
        if(a>=0xc2&&a<=0xdf){n=1;cp=a&31;min=0x80;}
        else if(a>=0xe0&&a<=0xef){n=2;cp=a&15;min=0x800;}
        else if(a>=0xf0&&a<=0xf4){n=3;cp=a&7;min=0x10000;}else return false;
        if(n>s.size()-i)return false;
        for(unsigned j=0;j<n;++j){unsigned b=static_cast<unsigned char>(s[i++]);if((b&192)!=128)return false;cp=(cp<<6)|(b&63);}
        if(cp<min||cp>0x10ffff||(cp>=0xd800&&cp<=0xdfff))return false;
    }return true;
}
[[nodiscard]] inline bool validClose(std::string_view s){
    if(s.empty())return true; if(s.size()<2)return false;
    unsigned code=(unsigned(static_cast<unsigned char>(s[0]))<<8)|static_cast<unsigned char>(s[1]);
    if(!((code>=1000&&code<=1014&&code!=1004&&code!=1005&&code!=1006)||(code>=3000&&code<=4999)))return false;
    return utf8(s.substr(2));
}
[[nodiscard]] inline bool validSequence(unsigned active, size_t accumulated, const Frame &f){
    if(f.opcode>=8)return true;
    if(f.opcode==0)return active!=0&&accumulated<=maxMessage&&f.length<=maxMessage-accumulated;
    return active==0;
}
inline std::string_view trim(std::string_view v){
    while(!v.empty()&&(v.front()==' '||v.front()=='\t'))v.remove_prefix(1);
    while(!v.empty()&&(v.back()==' '||v.back()=='\t'))v.remove_suffix(1);
    return v;
}
inline char lowerAscii(char c){return c>='A'&&c<='Z'?char(c-'A'+'a'):c;}
inline bool iequal(std::string_view a,std::string_view b){
    if(a.size()!=b.size())return false;
    for(size_t i=0;i<a.size();++i)if(lowerAscii(a[i])!=lowerAscii(b[i]))return false;
    return true;
}
inline bool containsToken(std::string_view list,std::string_view token,bool ignoreCase){
    if(token.empty())return false;
    for(;;){auto end=list.find(',');const auto item=trim(list.substr(0,end));
        if(ignoreCase?iequal(item,token):item==token)return true;
        if(end==std::string_view::npos)return false;
        list.remove_prefix(end+1);
    }
}
// Header excludes the final CRLFCRLF. expectedAccept is SHA1(key+RFC GUID), base64.
// Ynison's proprietary offered protocol also permits an exact full-header echo.
[[nodiscard]] inline bool validHandshake(std::string_view header,std::string_view expectedAccept,std::string_view offered){
    if(header.size()>maxHeader||expectedAccept.empty())return false;
    auto end=header.find("\r\n"); if(end==std::string_view::npos)return false;
    const auto status=header.substr(0,end);
    if(status!="HTTP/1.1 101"&&!status.starts_with("HTTP/1.1 101 "))return false;
    for(unsigned char c:status)if(c<32||c==127)return false;
    header.remove_prefix(end+2);
    bool accept=false,upgrade=false,connection=false,protocol=false;
    while(!header.empty()){
        end=header.find("\r\n"); const auto line=header.substr(0,end);
        const auto colon=line.find(':');if(colon==std::string_view::npos||colon==0)return false;
        const auto name=line.substr(0,colon);const auto value=trim(line.substr(colon+1));
        for(unsigned char c:name)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||std::string_view("!#$%&'*+-.^_`|~").find(char(c))!=std::string_view::npos))return false;
        for(unsigned char c:value)if((c<32&&c!='\t')||c==127)return false;
        if(iequal(name,"sec-websocket-accept")){if(accept||value!=expectedAccept)return false;accept=true;}
        else if(iequal(name,"upgrade"))upgrade=upgrade||containsToken(value,"websocket",true);
        else if(iequal(name,"connection"))connection=connection||containsToken(value,"upgrade",true);
        else if(iequal(name,"sec-websocket-extensions"))return false;
        else if(iequal(name,"sec-websocket-protocol")){
            if(protocol||value.empty()||(value!=offered&&!containsToken(offered,value,false)))return false;
            protocol=true;
        }
        if(end==std::string_view::npos)break;
        header.remove_prefix(end+2);
    }
    return accept&&upgrade&&connection;
}

}
