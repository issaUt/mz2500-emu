#ifndef MZ2500_FILE_SETTINGS_TEXT_H
#define MZ2500_FILE_SETTINGS_TEXT_H
#include <string>
#ifdef _WIN32
#include "process_channel.h"
#else
#include <codecvt>
#include <locale>
#endif
namespace mzpico { namespace file {
inline std::string host_text(const char* text){
#ifdef _WIN32
    if(!text || !*text)return {};
    const int n=MultiByteToWideChar(CP_ACP,MB_ERR_INVALID_CHARS,text,-1,nullptr,0);
    if(!n)return {};
    std::vector<wchar_t> result(std::size_t(n),0);
    if(!MultiByteToWideChar(CP_ACP,MB_ERR_INVALID_CHARS,text,-1,result.data(),n))return {};
    return utf8(result.data());
#else
    return text?text:"";
#endif
}
inline std::string host_text(const wchar_t* text){
#ifdef _WIN32
    return utf8(text);
#else
    try{return text?std::wstring_convert<std::codecvt_utf8<wchar_t>>().to_bytes(text):"";}
    catch(const std::range_error&){return {};}
#endif
}
}}
#endif
