#include "stream_protocol.h"
#ifndef MZ2500_READONLY_FILE_PROCESS_CHANNEL_H
#define MZ2500_READONLY_FILE_PROCESS_CHANNEL_H
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "../device_control.h"
#include "../link_status.h"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <spawn.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace mzpico { namespace file {
#ifdef _WIN32
inline std::string utf8(const wchar_t* text) {
    if(!text || !*text)return {};
    const int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text,-1,nullptr,0,nullptr,nullptr);
    if(!n)return {};
    std::vector<char> bytes(std::size_t(n),0);
    if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text,-1,bytes.data(),n,nullptr,nullptr))return {};
    return std::string(bytes.data());
}
inline std::wstring wide(const std::string& text) {
    const int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.c_str(),-1,nullptr,0);
    if(!n)return {};
    std::vector<wchar_t> bytes(std::size_t(n),0);
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.c_str(),-1,bytes.data(),n))return {};
    return std::wstring(bytes.data());
}
inline std::wstring quote(const std::wstring& text) {
    std::wstring out=L"\"";unsigned slashes=0;
    for(wchar_t ch:text) {
        if(ch==L'\\'){++slashes;continue;}
        out.append(ch==L'"'?slashes*2+1:slashes,L'\\');slashes=0;out+=ch;
    }
    out.append(slashes*2,L'\\');out+=L'"';return out;
}
#endif

// One process slot for the application. Never respawn on request/reset/timeout.
// A retiring worker still counts as occupied until it has actually exited.
struct ProcessSlot {
    uint32_t exit_code=0,start_error=0,read_error=0,write_error=0,wait_error=0,start_stage=control::SpawnStage;
    bool exit_code_valid=false;
#ifdef _WIN32
    HANDLE process=nullptr,input=nullptr,output=nullptr;
#else
    pid_t process=-1;int input=-1,output=-1;
#endif
    bool pipes_open()const {
#ifdef _WIN32
        return input!=nullptr || output!=nullptr;
#else
        return input>=0 || output>=0;
#endif
    }
    bool occupied() {
#ifdef _WIN32
        if(!process)return false;
        const auto waited=WaitForSingleObject(process,0);
        if(waited==WAIT_TIMEOUT)return true;
        if(waited!=WAIT_OBJECT_0){wait_error=GetLastError();return true;}
        DWORD code=0;
        if(waited==WAIT_OBJECT_0 && GetExitCodeProcess(process,&code)){exit_code=code;exit_code_valid=true;}
        else wait_error=GetLastError();
        CloseHandle(process);process=nullptr;return false;
#else
        if(process<0)return false;
        int status=0;const auto n=waitpid(process,&status,WNOHANG);
        if(n==0 || (n<0 && errno==EINTR))return true;
        if(n==process){exit_code=uint32_t(WIFEXITED(status)?WEXITSTATUS(status):128+WTERMSIG(status));exit_code_valid=true;}
        else if(n<0)wait_error=uint32_t(errno);
        process=-1;return false;
#endif
    }
    void pipes_close() {
#ifdef _WIN32
        if(input)CloseHandle(input);
        if(output)CloseHandle(output);
        input=output=nullptr;
#else
        if(input>=0)::close(input);
        if(output>=0)::close(output);
        input=output=-1;
#endif
    }
    bool start(const std::vector<std::string>& args) {
        if(args.empty() || occupied())return false;
        pipes_close();
        start_error=read_error=write_error=wait_error=0;exit_code_valid=false;start_stage=control::PipeCreateStage;
#ifdef _WIN32
        SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES),nullptr,TRUE};
        HANDLE child_input=nullptr,child_output=nullptr,error=nullptr;
        if(!CreatePipe(&child_input,&input,&security,4096) || !CreatePipe(&output,&child_output,&security,4096)) {
            start_error=GetLastError();
            if(child_input)CloseHandle(child_input);
            if(child_output)CloseHandle(child_output);
            pipes_close();return false;
        }
        bool handles_ready=SetHandleInformation(input,HANDLE_FLAG_INHERIT,0)!=FALSE;
        if(!handles_ready)start_error=GetLastError();
        const bool output_ready=SetHandleInformation(output,HANDLE_FLAG_INHERIT,0)!=FALSE;
        if(!output_ready && !start_error)start_error=GetLastError();
        handles_ready=output_ready && handles_ready;
        error=CreateFileW(L"NUL",GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&security,OPEN_EXISTING,0,nullptr);
        if(error==INVALID_HANDLE_VALUE && !start_error)start_error=GetLastError();
        STARTUPINFOEXW startup{};startup.StartupInfo.cb=sizeof(startup);
        startup.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput=child_input;startup.StartupInfo.hStdOutput=child_output;
        startup.StartupInfo.hStdError=error;
        SIZE_T bytes=0;InitializeProcThreadAttributeList(nullptr,1,0,&bytes);
        std::vector<uint8_t> attributes(bytes);
        startup.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
        const bool initialized=InitializeProcThreadAttributeList(startup.lpAttributeList,1,0,&bytes)!=FALSE;
        if(!initialized && !start_error)start_error=GetLastError();
        bool ready=initialized && handles_ready;
        HANDLE inherited[]={child_input,child_output,error};
        if(ready)ready=UpdateProcThreadAttribute(startup.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                               inherited,sizeof(inherited),nullptr,nullptr)!=FALSE;
        if(!ready && !start_error)start_error=GetLastError();
        std::wstring command;
        for(const auto& arg:args){if(!command.empty())command+=L' ';command+=quote(wide(arg));}
        std::vector<wchar_t> writable(command.begin(),command.end());writable.push_back(0);
        PROCESS_INFORMATION info{};
        if(ready && error!=INVALID_HANDLE_VALUE)start_stage=control::SpawnStage;
        const bool ok=ready && error!=INVALID_HANDLE_VALUE && CreateProcessW(nullptr,writable.data(),nullptr,nullptr,TRUE,
            CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT,nullptr,nullptr,&startup.StartupInfo,&info)!=FALSE;
        if(!ok && !start_error)start_error=GetLastError();
        if(initialized)DeleteProcThreadAttributeList(startup.lpAttributeList);
        CloseHandle(child_input);CloseHandle(child_output);if(error!=INVALID_HANDLE_VALUE)CloseHandle(error);
        if(!ok){pipes_close();return false;}
        CloseHandle(info.hThread);process=info.hProcess;return true;
#else
        int in[2],out[2];
        if(socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,in)){start_error=uint32_t(errno);return false;}
        if(pipe2(out,O_CLOEXEC)){start_error=uint32_t(errno);::close(in[0]);::close(in[1]);return false;}
        posix_spawn_file_actions_t actions;posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_adddup2(&actions,in[0],STDIN_FILENO);
        posix_spawn_file_actions_adddup2(&actions,out[1],STDOUT_FILENO);
        posix_spawn_file_actions_addopen(&actions,STDERR_FILENO,"/dev/null",O_WRONLY,0);
        posix_spawn_file_actions_addclose(&actions,in[1]);posix_spawn_file_actions_addclose(&actions,out[0]);
        std::vector<char*> argv;for(const auto& arg:args)argv.push_back(const_cast<char*>(arg.c_str()));argv.push_back(nullptr);
        start_stage=control::SpawnStage;
        const int error=posix_spawnp(&process,args[0].c_str(),&actions,nullptr,argv.data(),environ);
        posix_spawn_file_actions_destroy(&actions);::close(in[0]);::close(out[1]);
        if(error){start_error=uint32_t(error);::close(in[1]);::close(out[0]);process=-1;return false;}
        input=in[1];output=out[0];
        if(fcntl(input,F_SETFL,O_NONBLOCK) || fcntl(output,F_SETFL,O_NONBLOCK)){start_error=uint32_t(errno);pipes_close();return false;}
        return true;
#endif
    }
    std::ptrdiff_t write(const uint8_t* data,std::size_t size) {
#ifdef _WIN32
        if(!input)return -1;
        DWORD sent=0;
        // At most one <=300-byte request plus one reset occupies a 4096-byte pipe.
        if(!WriteFile(input,data,DWORD(size),&sent,nullptr)){write_error=GetLastError();return -1;}
        return sent;
#else
        if(input<0)return -1;
        const auto n=::send(input,data,size,MSG_DONTWAIT|MSG_NOSIGNAL);
        if(n<0 && (errno==EAGAIN || errno==EWOULDBLOCK || errno==EINTR))return 0;
        if(n<0)write_error=uint32_t(errno);
        return n>=0?n:-1;
#endif
    }
    std::ptrdiff_t read(uint8_t* data,std::size_t size) {
#ifdef _WIN32
        if(!output)return -1;
        DWORD available=0,got=0;
        if(!PeekNamedPipe(output,nullptr,0,nullptr,&available,nullptr)){read_error=GetLastError();return -1;}
        if(!available)return 0;
        if(!ReadFile(output,data,DWORD((std::min)(size,std::size_t(available))),&got,nullptr)){read_error=GetLastError();return -1;}
        if(!got)read_error=ERROR_HANDLE_EOF;
        return got?got:-1;
#else
        if(output<0)return -1;
        const auto n=::read(output,data,size);
        if(n<0 && (errno==EAGAIN || errno==EWOULDBLOCK || errno==EINTR))return 0;
        if(n<=0)read_error=n<0?uint32_t(errno):0;
        return n>0?n:(n==0?-1:n);
#endif
    }
};
inline ProcessSlot& process_slot(){static ProcessSlot value;return value;}

class ProcessChannel {
    bool management_=false,normal_active_=false,control_active_=false,control_done_=false;
    std::vector<uint8_t> control_input_,control_output_,control_buffer_,reset_request_;
    bool started_=false,dead_=false,ready_=false,sync_sent_=false;
    bool retiring_=false;
    std::vector<std::string> arguments_;
    std::vector<uint8_t> discard_,incoming_;
    void die(){dead_=true;if(started_)process_slot().pipes_close();}
public:
    ProcessChannel()=default;
    ProcessChannel(const ProcessChannel&)=delete;
    ProcessChannel& operator=(const ProcessChannel&)=delete;
    ~ProcessChannel(){if(started_)process_slot().pipes_close();}
    bool start(const std::vector<std::string>& args){
        management_=std::find(args.begin(),args.end(),"--device-control-v1")!=args.end();
        if(started_ || retiring_)return false;
        if(process_slot().occupied() && !process_slot().pipes_open()){
            arguments_=args;retiring_=true;return true;
        }
        started_=process_slot().start(args);dead_=!started_;return started_;
    }
    bool enabled()const{return started_ || retiring_;}
    void close(){ready_=false;normal_active_=false;control_active_=control_done_=false;control_input_.clear();incoming_.insert(incoming_.end(),control_buffer_.begin(),control_buffer_.end());control_buffer_.clear();} // Queue a session boundary, never respawn.
    int connect_base(){
        if(retiring_){
            if(process_slot().occupied())return 0;
            retiring_=false;started_=process_slot().start(arguments_);dead_=!started_;arguments_.clear();
        }
        if(!started_ || dead_)return -1;
        if(ready_)return 1;
        if(!sync_sent_){
            const uint8_t reset[2]={0,0};const auto n=process_slot().write(reset,2);
            if(n<0 || (n && n!=2)){die();return -1;}
            if(!n)return 0;
            sync_sent_=true;discard_=std::move(incoming_);incoming_.clear();
        }
        uint8_t buffer[144];const auto n=process_slot().read(buffer,sizeof(buffer));
        if(n<0){die();return -1;}
        discard_.insert(discard_.end(),buffer,buffer+n);
        while(discard_.size()>=2){
            const std::size_t size=discard_[0]|(std::size_t(discard_[1])<<8);
            if(management_ && size==65535){
                if(discard_.size()<4)break;const unsigned control_size=discard_[2]|(unsigned(discard_[3])<<8);
                if(control_size<32 || control_size>128){die();return -1;}if(discard_.size()<control_size+4)break;
                discard_.erase(discard_.begin(),discard_.begin()+control_size+4);continue;
            }
            if(!size){
                if(discard_.size()!=2){die();return -1;}
                discard_.clear();sync_sent_=false;ready_=true;return 1;
            }
            if(size<14 || size>526){die();return -1;}
            if(discard_.size()<size+2)break;
            discard_.erase(discard_.begin(),discard_.begin()+size+2);
        }
        return 0;
    }
    std::vector<uint8_t> manage(const std::vector<uint8_t>& request){
        if(!management_)return control::response(request,control::Unsupported);
        if(dead_)return control::response(request,control::BackendDown);
        if(normal_active_)return control::response(request,control::Busy);
        const int connected=connect_base();if(connected<0)return control::response(request,control::BackendDown);if(!connected)return control::response(request,control::Pending);
        if(control_input_==request && control_done_){auto result=control_output_;control::Request decoded;control::decode(request,decoded);if(decoded.read_only())control_input_.clear();return result;}
        if(control_active_ && control_input_!=request)return control::response(request,control::Busy);
        if(!control_active_){
            std::vector<uint8_t> wire{255,255,uint8_t(request.size()),0};wire.insert(wire.end(),request.begin(),request.end());
            const auto sent=process_slot().write(wire.data(),wire.size());if(sent<0 || (sent && std::size_t(sent)!=wire.size())){die();return control::response(request,control::BackendDown);}if(!sent)return control::response(request,control::Pending);
            control_input_=request;control_output_.clear();control_buffer_.clear();control_done_=false;control_active_=true;
        }
        uint8_t buffer[144];const auto n=process_slot().read(buffer,sizeof(buffer));if(n<0){die();return control::response(request,control::BackendDown);}
        control_buffer_.insert(control_buffer_.end(),buffer,buffer+n);
        if(control_buffer_.size()>132){die();return control::response(request,control::IoError);}
        if(control_buffer_.size()<4)return control::response(request,control::Pending);
        const unsigned size=control_buffer_[2]|(unsigned(control_buffer_[3])<<8);
        if(control_buffer_[0]!=255 || control_buffer_[1]!=255 || size<32 || size>128 || control_buffer_.size()>size+4){die();return control::response(request,control::IoError);}
        if(control_buffer_.size()!=size+4)return control::response(request,control::Pending);
        control_output_.assign(control_buffer_.begin()+4,control_buffer_.end());
        if(!control::valid_reply(request,control_output_)){die();return control::response(request,control::IoError);}
        control_done_=true;control_active_=false;
        auto result=control_output_;control::Request decoded;control::decode(request,decoded);if(decoded.read_only())control_input_.clear();return result;
    }
    void reset_management(uint32_t epoch){
        if(!management_)return;
        reset_request_.assign(28,0);control::put(reset_request_,0,epoch,4);control::put(reset_request_,8,0x4649,2);control::put(reset_request_,10,control::Caps,2);reset_request_[12]=1;
    }
    int connect(){
        if(!reset_request_.empty()){auto result=manage(reset_request_);const auto code=control::get(result,12,2);if(code==control::Pending || code==control::Busy)return 0;reset_request_.clear();if(code!=control::Ok || !(control::get(result,20,4)&control::CanLog))return -1;}
        if(control_active_)return 0;return connect_base();
    }
    std::ptrdiff_t write(const uint8_t* data,std::size_t size){
        if(control_active_ || !reset_request_.empty())return 0;
        if(!ready_ || dead_ || size>stream::write_frame_bytes+2)return -1;
        const auto n=process_slot().write(data,size);
        if(n<0 || (n && std::size_t(n)!=size)){die();return -1;}
        if(n)normal_active_=true;
        return n;
    }
    std::ptrdiff_t read(uint8_t* data,std::size_t size){
        if(control_active_)return 0;
        if(!ready_ || dead_)return -1;
        uint8_t buffer[528];const auto n=process_slot().read(buffer,sizeof(buffer));
        if(n<0){die();return -1;}
        incoming_.insert(incoming_.end(),buffer,buffer+n);
        if(incoming_.size()<2)return 0;
        const std::size_t length=incoming_[0]|(std::size_t(incoming_[1])<<8);
        if(length<14 || length>526 || incoming_.size()>length+2){die();return -1;}
        if(incoming_.size()<length+2)return 0;
        if(size<incoming_.size()){die();return -1;}
        // Never expose half a frame: close/connect can safely discard an old reply.
        std::memcpy(data,incoming_.data(),incoming_.size());
        const auto result=std::ptrdiff_t(incoming_.size());incoming_.clear();normal_active_=false;return result;
    }
};
}}
#endif
