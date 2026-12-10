#pragma once
#include <string>
#include <vector>
#include <stdexcept>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif
namespace axon {
// Child processes receive the same UTF-8 paths used by the host, including on Windows.
inline std::vector<std::string> process_arguments(int argc, char** argv) {
    std::vector<std::string> result;
#ifdef _WIN32
    int count=0;
    auto args=CommandLineToArgvW(GetCommandLineW(),&count);
    if(!args)throw std::runtime_error("cannot read Unicode process arguments");
    try {
        for(int i=0;i<count;++i) {
            int size=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,args[i],-1,nullptr,0,nullptr,nullptr);
            if(size<=0)throw std::runtime_error("invalid Unicode process argument");
            std::string value(static_cast<size_t>(size),'\0');
            WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,args[i],-1,value.data(),size,nullptr,nullptr);
            value.pop_back();result.push_back(std::move(value));
        }
    }catch(...){LocalFree(args);throw;}
    LocalFree(args);
#else
    for(int i=0;i<argc;++i)result.emplace_back(argv[i]);
#endif
    return result;
}
} // namespace axon
