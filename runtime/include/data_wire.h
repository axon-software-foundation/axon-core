#pragma once
#include "interfaces.hpp"
#include <filesystem>
#include <fstream>
#include <cmath>
#include <stdexcept>
#include <limits>
#include <algorithm>
#include <chrono>
#include <thread>

namespace axon {
AxonValue json_parse(const std::string&);
std::string json_stringify(const AxonValue&, int);
namespace data_wire {
using V = AxonValue;
inline constexpr const char* protocol = "axon.db/1";
inline constexpr size_t max_frame = 512U * 1024U * 1024U;
inline V str(const std::string& value) {return V::from(value);}
inline V dict() { V v; v.kind=V::Kind::Dict; return v; }
inline V list() { V v; v.kind=V::Kind::List; return v; }
[[noreturn]] inline void fail(const std::string& message) { throw std::runtime_error("SqlError: external adapter: "+message); }
inline V encode(const V& v, unsigned depth=0) {
    if(depth>60) fail("value nesting limit exceeded");
    V out=list();
    switch(v.kind) {
    case V::Kind::Collection:
    case V::Kind::Context:
    case V::Kind::CollectionHandle:
    case V::Kind::Embedding:
    case V::Kind::EmbeddingClient: fail("native embedding resources cannot cross the data wire");
    case V::Kind::Database: fail("database declarations cannot cross the data wire");
    case V::Kind::Null: out.list={str("null")}; break;
    case V::Kind::Bool: out.list={str("bool"),v}; break;
    case V::Kind::Number:
        if(!std::isfinite(v.n)) fail("non-finite wire number");
        out.list={str("number"),v}; break;
    case V::Kind::String: out.list={str("string"),v}; break;
    case V::Kind::Bytes: {
        static const char hex[]="0123456789abcdef"; std::string data; data.reserve(v.bytes.size()*2);
        for(auto c:v.bytes) {data+=hex[c>>4];data+=hex[c&15];}
        out.list={str("bytes"),V::from(data)}; break;
    }
    case V::Kind::List: {
        V data=list(); for(const auto& item:v.list)data.list.push_back(encode(item,depth+1));
        out.list={str("list"),std::move(data)}; break;
    }
    case V::Kind::Dict: {
        V data=dict(); for(const auto& item:v.dict)data.dict.emplace(item.first,encode(item.second,depth+1));
        out.list={str("dict"),std::move(data)}; break;
    }
    }
    return out;
}
inline V decode(const V& value, unsigned depth=0) {
    if(depth>60||value.kind!=V::Kind::List||value.list.empty()||value.list[0].kind!=V::Kind::String)fail("invalid typed wire value");
    const auto& tag=value.list[0].s;
    if(tag=="null"&&value.list.size()==1)return V();
    if(value.list.size()!=2)fail("invalid typed wire payload");
    const auto& data=value.list[1];
    if((tag=="bool"&&data.kind==V::Kind::Bool)||(tag=="string"&&data.kind==V::Kind::String))return data;
    if(tag=="number"&&data.kind==V::Kind::Number&&std::isfinite(data.n))return data;
    if(tag=="bytes"&&data.kind==V::Kind::String) {
        if(data.s.size()%2)fail("invalid wire bytes");
        auto digit=[](char c)->unsigned {if(c>='0'&&c<='9')return static_cast<unsigned>(c-'0');if(c>='a'&&c<='f')return static_cast<unsigned>(c-'a'+10);fail("invalid wire hex");};
        V out;out.kind=V::Kind::Bytes;out.bytes.reserve(data.s.size()/2);
        for(size_t i=0;i<data.s.size();i+=2)out.bytes.push_back(static_cast<uint8_t>((digit(data.s[i])<<4)|digit(data.s[i+1])));
        return out;
    }
    if(tag=="list"&&data.kind==V::Kind::List) {V out=list();for(const auto& item:data.list)out.list.push_back(decode(item,depth+1));return out;}
    if(tag=="dict"&&data.kind==V::Kind::Dict) {V out=dict();for(const auto& item:data.dict)out.dict.emplace(item.first,decode(item.second,depth+1));return out;}
    fail("unsupported typed wire value");
}
inline const V& field(const V& object,const char* key) {
    if(object.kind!=V::Kind::Dict)fail("expected protocol object");
    auto it=object.dict.find(key);if(it==object.dict.end())fail("missing protocol field "+std::string(key));return it->second;
}
inline std::string text(const V& object,const std::string& key) {
    const auto& v=field(object,key.c_str());if(v.kind!=V::Kind::String||v.s.find('\0')!=std::string::npos)fail("invalid protocol field "+key);return v.s;
}
inline uint64_t id(const std::string& s) {
    if(s.empty()||s.size()>20||s.find_first_not_of("0123456789")!=std::string::npos)fail("invalid protocol identifier");
    try {const auto n=std::stoull(s);if(std::to_string(n)==s)return n;}catch(const std::out_of_range&){}
    fail("invalid protocol identifier");
}
// A published frame is immutable. Retry only Windows sharing/byte-lock conflicts
// while reading that same frame; never resubmit a database operation.
inline V read(const std::filesystem::path& path, const ExecutionControl* control=nullptr) {
#ifdef _WIN32
    const auto end=std::chrono::steady_clock::now()+std::chrono::milliseconds(500);
    auto wait_lock=[&](DWORD code) {
        if(code!=ERROR_SHARING_VIOLATION && code!=ERROR_LOCK_VIOLATION) return false;
        if(control) control->check();
        if(std::chrono::steady_clock::now()>=end) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        return true;
    };
    HANDLE handle=INVALID_HANDLE_VALUE;
    for(;;) {
        handle=CreateFileW(path.c_str(),GENERIC_READ,
            FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,
            OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
        if(handle!=INVALID_HANDLE_VALUE) break;
        const auto code=GetLastError();
        if(!wait_lock(code)) fail("cannot open protocol frame (Windows error "+std::to_string(code)+")");
    }
    struct Guard {HANDLE value;~Guard(){CloseHandle(value);}} guard{handle};
    LARGE_INTEGER size{};
    if(!GetFileSizeEx(handle,&size)) fail("cannot size protocol frame (Windows error "+std::to_string(GetLastError())+")");
    if(size.QuadPart<0 || static_cast<unsigned long long>(size.QuadPart)>max_frame) fail("oversized protocol frame");
    std::string data(static_cast<size_t>(size.QuadPart),'\0');
    size_t offset=0;
    while(offset<data.size()) {
        const auto wanted=static_cast<DWORD>(std::min<size_t>(data.size()-offset,1024U*1024U));
        DWORD received=0;
        if(!ReadFile(handle,data.data()+offset,wanted,&received,nullptr)) {
            const auto code=GetLastError();
            if(!received && wait_lock(code)) continue;
            fail("cannot read protocol frame (Windows error "+std::to_string(code)+")");
        }
        if(!received) fail("truncated protocol frame");
        offset+=received;
    }
#else
    // Size and read through one open stream, avoiding a separate path metadata lookup.
    (void)control;
    std::ifstream in(path,std::ios::binary|std::ios::ate);
    if(!in) fail("cannot open protocol frame");
    const auto end=in.tellg();
    if(end<0 || static_cast<unsigned long long>(end)>max_frame) fail("missing or oversized protocol frame");
    std::string data(static_cast<size_t>(end),'\0');
    in.seekg(0);
    in.read(data.data(),static_cast<std::streamsize>(data.size()));
    if(!in || static_cast<size_t>(in.gcount())!=data.size()) fail("cannot read protocol frame");
#endif
    return json_parse(data);
}
inline void write(const std::filesystem::path& path,const V& value) {
    const auto data=json_stringify(value,0);if(data.size()>max_frame)fail("protocol frame byte limit exceeded");
    auto temporary=path;temporary+=".tmp";
    try {
        {std::ofstream out(temporary,std::ios::binary);out.write(data.data(),static_cast<std::streamsize>(data.size()));if(!out)fail("cannot write protocol frame");}
        std::filesystem::rename(temporary,path);
    }catch(...){std::error_code error;std::filesystem::remove(temporary,error);throw;}

}
inline void remove(const std::filesystem::path& path) noexcept {std::error_code error;std::filesystem::remove(path,error);}
inline void check_protocol(const V& v) {if(text(v,"protocol")!=protocol)fail("unsupported database protocol");}
inline V envelope() {V out=dict();out.dict["protocol"]=str(protocol);return out;}
} // namespace data_wire
} // namespace axon
