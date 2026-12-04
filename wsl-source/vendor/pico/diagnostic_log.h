#ifndef MZ2500_PICO_DIAGNOSTIC_LOG_H
#define MZ2500_PICO_DIAGNOSTIC_LOG_H
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace mzpico { namespace diagnostic {
constexpr unsigned log_generations=8,log_byte_limit=256*1024;
inline unsigned role_index(const char* role){return std::strcmp(role,"midi-helper")==0?0:std::strcmp(role,"midi-client")==0?1:2;}
inline std::atomic<bool>* switches(){struct State {std::atomic<bool> value[3];State(){for(auto& v:value)v.store(false);}};static State state;return state.value;}
inline void configure(const char* role,bool value){switches()[role_index(role)].store(value);}
inline bool enabled(const char* role){return switches()[role_index(role)].load();}
inline bool environment_enabled(bool fallback=false){
#ifdef _WIN32
    wchar_t text[2]={};const DWORD n=GetEnvironmentVariableW(L"MZ2500_PICO_LOG",text,2);if(n==1 && (text[0]==L'0' || text[0]==L'1'))return text[0]==L'1';
#else
    const char* text=std::getenv("MZ2500_PICO_LOG");if(text && (std::strcmp(text,"0")==0 || std::strcmp(text,"1")==0))return text[0]=='1';
#endif
    return fallback;
}
inline bool arguments_enabled(const std::vector<std::string>& args){bool value=environment_enabled();for(std::size_t i=1;i+1<args.size();++i)if(args[i]=="--log"){if(args[i+1]=="on")value=true;if(args[i+1]=="off")value=false;}return value;}
class Log {
    const char* role_;std::mutex mutex_;bool attempted_=false;
    unsigned bytes_=0,wrap_=0;unsigned long sequence_=0;
    std::atomic<bool> available_{false};
#ifdef _WIN32
    HANDLE file_=INVALID_HANDLE_VALUE;
    static std::wstring env(const wchar_t* key){
        const DWORD n=GetEnvironmentVariableW(key,nullptr,0);if(!n || n>32768)return {};
        std::vector<wchar_t> value(n,0);if(!GetEnvironmentVariableW(key,value.data(),n))return {};return value.data();
    }
    static bool directories(const std::wstring& path){
        for(std::size_t i=1;i<path.size();++i)if(path[i]==L'/' || path[i]==L'\\'){
            if(i==2 && path[1]==L':')continue;
            CreateDirectoryW(path.substr(0,i).c_str(),nullptr);
        }
        return CreateDirectoryW(path.c_str(),nullptr) || GetLastError()==ERROR_ALREADY_EXISTS;
    }
#else
    int file_=-1;
    static std::string env(const char* key){const char* p=std::getenv(key);return p?p:"";}
    static bool directories(const std::string& path){
        for(std::size_t i=1;i<path.size();++i)if(path[i]=='/')::mkdir(path.substr(0,i).c_str(),0700);
        return ::mkdir(path.c_str(),0700)==0 || errno==EEXIST;
    }
#endif
    void open(){
        if(attempted_)return;
        attempted_=true;
#ifdef _WIN32
        auto dir=env(L"MZ2500_PICO_LOG_DIR");
        if(dir.empty()){dir=env(L"LOCALAPPDATA");if(dir.empty())dir=env(L"TEMP");if(dir.empty())return;dir+=L"\\CommonSourceCodeProject\\emumz2500\\logs";}
        if(!directories(dir))return;
        struct Slot {unsigned index;uint64_t time;};std::array<Slot,log_generations> slots;
        const std::wstring role(role_,role_+std::strlen(role_));
        for(unsigned i=0;i<slots.size();++i){
            WIN32_FILE_ATTRIBUTE_DATA data{};uint64_t time=0;
            auto path=dir+L"\\"+role+L"-"+std::to_wstring(i)+L".log";
            if(GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&data))time=(uint64_t(data.ftLastWriteTime.dwHighDateTime)<<32)|data.ftLastWriteTime.dwLowDateTime;
            slots[i]={i,time};
        }
        std::sort(slots.begin(),slots.end(),[](const Slot& a,const Slot& b){return a.time<b.time;});
        for(const auto& slot:slots){
            const auto path=dir+L"\\"+role+L"-"+std::to_wstring(slot.index)+L".log";
            file_=CreateFileW(path.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(file_==INVALID_HANDLE_VALUE)continue;
            if(SetFilePointer(file_,0,nullptr,FILE_BEGIN)==INVALID_SET_FILE_POINTER || !SetEndOfFile(file_)){CloseHandle(file_);file_=INVALID_HANDLE_VALUE;continue;}
            break;
        }
#else
        auto dir=env("MZ2500_PICO_LOG_DIR");
        if(dir.empty()){dir=env("XDG_STATE_HOME");if(dir.empty()){dir=env("HOME");if(dir.empty())return;dir+="/.local/state";}dir+="/CommonSourceCodeProject/emumz2500/logs";}
        if(!directories(dir))return;
        struct Slot {unsigned index;time_t time;};std::array<Slot,log_generations> slots;
        for(unsigned i=0;i<slots.size();++i){struct stat s{};const auto path=dir+"/"+role_+"-"+std::to_string(i)+".log";slots[i]={i,::stat(path.c_str(),&s)==0?s.st_mtime:0};}
        std::sort(slots.begin(),slots.end(),[](const Slot& a,const Slot& b){return a.time<b.time;});
        for(const auto& slot:slots){
            const auto path=dir+"/"+role_+"-"+std::to_string(slot.index)+".log";
            int fd=::open(path.c_str(),O_WRONLY|O_CREAT|O_CLOEXEC,0600);if(fd<0)continue;
            if(::flock(fd,LOCK_EX|LOCK_NB) || ::ftruncate(fd,0)){::close(fd);continue;}
            file_=fd;break;
        }
#endif
    }
public:
    explicit Log(const char* role):role_(role){}
    bool available()const{return available_.load();}
    ~Log(){
#ifdef _WIN32
        if(file_!=INVALID_HANDLE_VALUE)CloseHandle(file_);
#else
        if(file_>=0)::close(file_);
#endif
    }
    void record(const char* event,const char* format,va_list args){
        std::lock_guard<std::mutex> lock(mutex_);open();
#ifdef _WIN32
        if(file_==INVALID_HANDLE_VALUE)return;
        const auto pid=GetCurrentProcessId();
#else
        if(file_<0)return;
        const auto pid=static_cast<unsigned long>(::getpid());
#endif
        char details[1536]={};std::vsnprintf(details,sizeof(details),format,args);
        const auto now=std::chrono::system_clock::now();const auto raw=std::chrono::system_clock::to_time_t(now);std::tm utc{};
#ifdef _WIN32
        gmtime_s(&utc,&raw);
#else
        gmtime_r(&raw,&utc);
#endif
        const auto tick=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        char line[2048];int n=std::snprintf(line,sizeof(line),"%04d-%02d-%02dT%02d:%02d:%02dZ pid=%lu role=%s record=%lu wrap=%u mono_us=%llu event=%s %s\n",
            utc.tm_year+1900,utc.tm_mon+1,utc.tm_mday,utc.tm_hour,utc.tm_min,utc.tm_sec,static_cast<unsigned long>(pid),role_,++sequence_,wrap_,static_cast<unsigned long long>(tick),event,details);
        if(n<=0)return;
        unsigned size=(std::min)(unsigned(n),unsigned(sizeof(line)-1));line[size-1]='\n';
        if(bytes_+size>log_byte_limit){
#ifdef _WIN32
            if(SetFilePointer(file_,0,nullptr,FILE_BEGIN)==INVALID_SET_FILE_POINTER || !SetEndOfFile(file_))return;
#else
            if(::lseek(file_,0,SEEK_SET)<0 || ::ftruncate(file_,0))return;
#endif
            bytes_=0;++wrap_;
        }
#ifdef _WIN32
        DWORD done=0;const bool ok=WriteFile(file_,line,size,&done,nullptr)!=FALSE && done==size;available_.store(ok);if(ok)bytes_+=done;
#else
        const auto done=::write(file_,line,size);available_.store(done==size);if(done>0)bytes_+=unsigned(done);
#endif
    }
};
inline Log& instance(const char* role){static Log* logs[3]={new Log("midi-helper"),new Log("midi-client"),new Log("file-helper")};return *logs[role_index(role)];}
inline void log(const char* role,const char* event,const char* format,...) noexcept {
    if(!enabled(role))return;
#ifdef _WIN32
    const DWORD saved=GetLastError();
#else
    const int saved=errno;
#endif
    va_list args;va_start(args,format);
    // Detached retiring workers may outlive static teardown; OS closes these process-lifetime handles.
    try{instance(role).record(event,format,args);}catch(...){}
    va_end(args);
#ifdef _WIN32
    SetLastError(saved);
#else
    errno=saved;
#endif
}
inline bool set_logging(const char* role,bool value) noexcept {
    if(!value){log(role,"logging_changed","enabled=0");configure(role,false);return true;}
    configure(role,true);log(role,"logging_changed","enabled=1");try{return instance(role).available();}catch(...){return false;}
}
}}
#endif
