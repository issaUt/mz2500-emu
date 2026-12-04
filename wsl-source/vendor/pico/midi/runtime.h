#ifndef MZ2500_MIDI_HOST_RUNTIME_H
#define MZ2500_MIDI_HOST_RUNTIME_H
#include "route.h"
#include "../file/settings_text.h"
#include <cstdlib>
#include <cstring>
namespace mzpico { namespace midi_host {
inline std::string environment(const char* key){
#ifdef _WIN32
    const auto name=file::wide(key);const DWORD n=GetEnvironmentVariableW(name.c_str(),nullptr,0);
    if(!n || n>32768)return {};
    std::vector<wchar_t> value(n,0);
    if(!GetEnvironmentVariableW(name.c_str(),value.data(),n))return {};
    return file::utf8(value.data());
#else
    const char* value=std::getenv(key);return value?value:std::string();
#endif
}
inline std::string executable_directory(){
#ifdef _WIN32
    wchar_t path[32768]={};const DWORD n=GetModuleFileNameW(nullptr,path,32768);
    if(!n || n>=32768)return {};
    const auto text=file::utf8(path);const auto slash=text.find_last_of("/\\");
#else
    char path[4096]={};const auto n=::readlink("/proc/self/exe",path,sizeof(path)-1);
    if(n<=0 || n>=std::ptrdiff_t(sizeof(path)-1))return {};
    const std::string text(path,std::size_t(n));const auto slash=text.find_last_of('/');
#endif
    return slash==std::string::npos?std::string():text.substr(0,slash);
}
inline std::string helper_path(){
    const auto override_path=environment("MZ2500_MIDI_HELPER");if(!override_path.empty())return override_path;
    const auto directory=executable_directory();if(directory.empty())return {};
    return directory+"/pico-midi/mz2500_midi_host.exe";
}
inline std::string helper_file_path(const std::string& program,const char* path){
#ifndef _WIN32
    if(program.size()>=4 && program.substr(program.size()-4)==".exe" &&
       std::strlen(path)>=7 && std::strncmp(path,"/mnt/",5)==0 && path[6]=='/'){
        std::string result;char drive=path[5];if(drive>='a' && drive<='z')drive=char(drive-'a'+'A');
        result+=drive;result+=":\\";result+=path+7;
        std::replace(result.begin()+3,result.end(),'/','\\');return result;
    }
#else
    (void)program;
#endif
    return path;
}
struct Selection {std::vector<std::string> arguments;Profile profile=Profile::Din31250;unsigned delay=0;};
inline const Selection& selection(unsigned slot,int output,const std::string& name,int delay,int profile){
    struct Latch {bool set=false;Selection value;};
    static std::array<Latch,2> latched;
    auto& latch=latched[slot];if(latch.set)return latch.value;
    latch.set=true;auto& value=latch.value;value.delay=delay>=0 && delay<=500?unsigned(delay):0;
    value.profile=profile==1?Profile::Host:Profile::Din31250;
    const auto program=helper_path();
    value.arguments={program,"--output",std::to_string(output),"--delay-ms",std::to_string(value.delay),
        "--profile",value.profile==Profile::Host?"host":"din31250"};
    if(!name.empty()){value.arguments.push_back("--device-name");value.arguments.push_back(name);}
    for(const auto& option:std::array<std::pair<const char*,const char*>,2>{{{"MZ2500_MIDI_MOCK_SINK","--mock-sink"},{"MZ2500_MIDI_TRACE","--trace"}}}){
        const auto path=environment(option.first);if(!path.empty()){value.arguments.push_back(option.second);value.arguments.push_back(helper_file_path(program,path.c_str()));}
    }
    const auto capacity=environment("MZ2500_MIDI_CAPACITY");if(!capacity.empty()){value.arguments.push_back("--capacity");value.arguments.push_back(capacity);}
    return value;
}
}}
#endif
