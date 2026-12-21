#include "../stream_protocol.h"
#include "file_host.h"
#include "transaction.h"
#include "root_config.h"
#include <cstdio>
#include <cstring>
#include "../../control_backend.h"
#include "../../diagnostic_log.h"
#include <chrono>
#ifdef _WIN32
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#else
#include <signal.h>
#endif
static bool receive(void* data,size_t count){
    auto p=static_cast<unsigned char*>(data);size_t n=0;
    while(n<count){auto got=fread(p+n,1,count-n,stdin);if(!got)return false;n+=got;}return true;
}
static int run(const std::vector<std::string>& args){
    namespace diagnostic=mzpico::diagnostic;
    namespace control=mzpico::control;
    const bool base_log=diagnostic::arguments_enabled(args);diagnostic::configure("file-helper",base_log);
    const char* stage="arguments";
    try{
        bool writable=false,control_enabled=false,managed_log=false;std::string path,base;
        for(size_t i=1;i<args.size();++i){
            if(args[i]=="--writable"){mzfile::require(!writable,mzfile::NotSupported);writable=true;}
            else if(args[i]=="--device-control-v1"){mzfile::require(!control_enabled,mzfile::NotSupported);control_enabled=true;}
            else if(args[i]=="--root"){mzfile::require(path.empty() && i+1<args.size(),mzfile::NotSupported);path=args[++i];}
            else if(args[i]=="--base"){mzfile::require(base.empty() && i+1<args.size(),mzfile::NotSupported);base=args[++i];}
            else if(args[i]=="--managed-log"){mzfile::require(i+1<args.size(),mzfile::NotSupported);auto value=args[++i];mzfile::require(value=="on" || value=="off",mzfile::NotSupported);managed_log=value=="on";}
            else if(args[i]=="--log"){mzfile::require(i+1<args.size(),mzfile::NotSupported);auto value=args[++i];mzfile::require(value=="on" || value=="off",mzfile::NotSupported);}
            else mzfile::require(false,mzfile::NotSupported);
        }
        mzfile::require(base.empty()!=path.empty(),mzfile::NotSupported);mzfile::require(base.empty() || !writable,mzfile::NotSupported);
        diagnostic::log("file-helper","start","control_v1=%u writable=%u",unsigned(control_enabled),unsigned(writable));
        stage="root.open";mzfile::FileRuntime runtime(base.empty()?path:base,base.empty()?".":"SHARE",writable);
        control::Hooks hooks;hooks.ready=[](){return true;};hooks.logging=[](bool enabled){return diagnostic::set_logging("file-helper",enabled);};
        hooks.capabilities=control::CanFileConfig;hooks.idle=[&](){return runtime.idle();};
        hooks.extension=[&](const control::Request& request,const control::Bytes& bytes){return runtime.manage(request,bytes);};
        control::Backend management(0x4649,hooks,base_log);
        management.restore(0,managed_log,0);
        auto write_reply=[&](const mzfile::Bytes& reply,bool control_reply){
            uint8_t prefix[]={255,255,uint8_t(reply.size()),uint8_t(reply.size()>>8)};uint8_t length[]={uint8_t(reply.size()),uint8_t(reply.size()>>8)};
            return fwrite(control_reply?prefix:length,1,control_reply?4u:2u,stdout)==(control_reply?4u:2u) && fwrite(reply.data(),1,reply.size(),stdout)==reply.size() && fflush(stdout)==0;
        };
        while(true){
            stage="frame.header";uint8_t header[2];if(!receive(header,2)){diagnostic::log("file-helper","exit","code=0 reason=eof");return 0;}
            size_t n=header[0]|size_t(header[1])<<8;
            if(n==0){stage="session.reset";runtime.reset_session();diagnostic::log("file-helper","reset","session=1");if(fwrite(header,1,2,stdout)!=2 || fflush(stdout)){diagnostic::log("file-helper","exit","code=1 stage=reset.write");return 1;}continue;}
            if(n==65535){
                stage="management.frame";mzfile::require(control_enabled && receive(header,2));n=header[0]|size_t(header[1])<<8;mzfile::require(n>=control::request_size && n<=control::max_request_size);
                mzfile::Bytes frame(n);mzfile::require(receive(frame.data(),n));const auto result=management.transact(frame);
                if(!write_reply(result,true)){diagnostic::log("file-helper","exit","code=1 stage=management.write");return 1;}continue;
            }
            stage="frame.body";mzfile::require(n>=20 && n<=mzpico::file::stream::write_frame_bytes);mzfile::Bytes frame(n);if(!receive(frame.data(),n)){diagnostic::log("file-helper","exit","code=0 stage=frame.eof");return 0;}
            const bool logging=diagnostic::enabled("file-helper");std::chrono::steady_clock::time_point started;
            if(logging)started=std::chrono::steady_clock::now();
            stage="operation";auto reply=runtime.process(frame);
            if(logging){
                const auto elapsed=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-started).count();
                const auto op=mzfile::u16(frame,10),status=mzfile::u16(reply,12);unsigned data=0;
                if(!status && op==3 && reply.size()>=26)data=mzfile::u16(reply,16);
                if(!status && (op==14 || op==41 || op==mzpico::file::stream::write_block) && frame.size()>=42)data=mzfile::u16(frame,40);
                diagnostic::log("file-helper","operation","epoch=%u request_id=%u op=%u status=%u request_bytes=%u response_bytes=%u data_bytes=%u elapsed_us=%llu stage=%s",mzfile::u32(frame,0),mzfile::u32(frame,4),unsigned(op),unsigned(status),unsigned(frame.size()),unsigned(reply.size()),data,static_cast<unsigned long long>(elapsed),runtime.diagnostic_stage());
            }
            if(!write_reply(reply,false)){diagnostic::log("file-helper","exit","code=1 stage=reply.write");return 1;}
        }
    }catch(const mzfile::Error& e){diagnostic::log("file-helper","exit","code=2 stage=%s status=%u",stage,unsigned(e.status));std::fprintf(stderr,"Native FILE candidate: status=%u\n",unsigned(e.status));return 2;}
    catch(...){diagnostic::log("file-helper","exit","code=3 stage=%s",stage);std::fprintf(stderr,"Native FILE candidate: internal error\n");return 3;}
}
#ifdef _WIN32
int wmain(int argc,wchar_t** argv){
    _setmode(_fileno(stdin),_O_BINARY);_setmode(_fileno(stdout),_O_BINARY);
    std::vector<std::string> args;
    for(int i=0;i<argc;++i){int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,argv[i],-1,nullptr,0,nullptr,nullptr);if(n<=0)return 2;
        std::vector<char> b(size_t(n),0);if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,argv[i],-1,b.data(),n,nullptr,nullptr))return 2;args.emplace_back(b.data());}
    return run(args);
}
#else
int main(int argc,char** argv){signal(SIGPIPE,SIG_IGN);return run(std::vector<std::string>(argv,argv+argc));}
#endif
