#include "root_config.h"
#include "storage.h"
#include "../../control_backend.h"
#include "text.h"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <functional>
#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif
using namespace mzfile;
namespace c=mzpico::control;
static unsigned checks=0;
static void check(bool ok){++checks;if(!ok)throw Error(250);}
static void mkdir_private(const std::string& path){
#ifdef _WIN32
    check(_mkdir(path.c_str())==0);
#else
    check(mkdir(path.c_str(),0700)==0);
#endif
}
static void put(const std::string& path,const std::string& text){std::ofstream f(path,std::ios::binary);check(bool(f));f<<text;f.close();check(bool(f));}
struct Client {
    FileRuntime runtime;c::Backend control;uint32_t id=0,file_id=0,session=0;
    static c::Hooks hooks(FileRuntime& runtime){c::Hooks h;h.capabilities=c::CanFileConfig;h.ready=[](){return true;};h.extension=[&](const c::Request& r,const Bytes& b){return runtime.manage(r,b);};return h;}
    explicit Client(const std::string& base):runtime(base),control(0x4649,hooks(runtime)){}
    Bytes request(uint16_t op,uint32_t owner=0,uint32_t token=0,uint16_t arg0=0,uint16_t arg1=0,const Bytes& extra={}){
        Bytes b(28+extra.size());c::put(b,0,1,4);c::put(b,4,op==c::FileConfigRead?0:++id,4);c::put(b,8,0x4649,2);c::put(b,10,op,2);b[12]=1;
        c::put(b,16,owner,4);c::put(b,20,token,4);c::put(b,24,arg0,2);c::put(b,26,arg1,2);for(size_t i=0;i<extra.size();++i)b[28+i]=extra[i];return b;
    }
    Bytes exchange(const Bytes& b,uint16_t code=0){auto r=control.transact(b);c::Request decoded;check(!c::decode(b,decoded) || c::valid_reply(b,r));if(c::get(r,12,2)!=code)std::fprintf(stderr,"control op=%u expected=%u actual=%u checks=%u\n",unsigned(c::get(b,10,2)),unsigned(code),unsigned(c::get(r,12,2)),checks);check(c::get(r,12,2)==code);return r;}
    Bytes get(bool trial=false,uint32_t token=0,uint16_t at=0,uint16_t code=0){return exchange(request(c::FileConfigRead,0,token,at,trial?1:0),code);}
    std::string path(bool trial=false){Bytes all;uint32_t token=0;uint16_t at=0;for(;;){auto r=get(trial,token,at);token=c::get(r,16,4);all.insert(all.end(),r.begin()+32,r.end());auto next=c::get(r,28,4);if(next==UINT32_MAX){check(!(r[15]&c::More));check(all.size()==c::get(r,24,4));break;}check((r[15]&c::More)!=0);at=uint16_t(next);}return cp932_decode(all);}
    uint32_t stage(const Bytes& path,uint32_t owner=7){uint32_t token=0;for(size_t at=0;at<path.size();){auto end=std::min(path.size(),at+100);auto b=request(c::FileRootStage,owner,token,uint16_t(at),uint16_t(path.size()),Bytes(path.begin()+at,path.begin()+end));auto r=exchange(b);check(exchange(b)==r);check(c::get(r,20,4)==end);token=c::get(r,16,4);at=end;}return token;}
    Bytes apply(uint32_t token,uint16_t mode,uint16_t code=0){return exchange(request(c::FileConfigApply,7,token,mode),code);}
    Bytes file(uint16_t op,const Bytes& body,uint16_t code=0){
        Bytes b;put32(b,1);put32(b,++file_id);put16(b,0x4649);put16(b,op);b.insert(b.end(),{1,0,0,0});put32(b,session);b.insert(b.end(),body.begin(),body.end());
        auto r=runtime.process(b);if(u16(r,12)!=code)std::fprintf(stderr,"file op=%u expected=%u actual=%u checks=%u\n",unsigned(op),unsigned(code),unsigned(u16(r,12)),checks);check(u16(r,12)==code);if(op==1 && !code)session=u32(r,18);return r;
    }
    static Bytes named(const std::string& name){Bytes b;put32(b,7);put16(b,uint16_t(name.size()));b.insert(b.end(),name.begin(),name.end());return b;}
};
int main(int argc,char** argv){
    try{
        require(argc==2);std::string base=argv[1];require(base.find("file-config-fixtures")!=std::string::npos,Denied);
        mkdir_private(base+"/SHARE");mkdir_private(base+"/OTHER");put(base+"/SHARE/marker.bin","old");put(base+"/OTHER/marker.bin","new");
        Client client(base);auto first=client.get();check((c::get(first,20,4)&3)==2);auto oldpath=client.path();check(oldpath.find("SHARE")!=std::string::npos);
        auto stable=c::get(first,16,4);client.apply(0,1);check((c::get(client.get(),20,4)&3)==3);client.get(false,stable,0,c::StaleSnapshot);
        client.file(1,{});auto opened=client.file(2,Client::named("marker.bin"));Bytes handle(opened.begin()+26,opened.end());
        client.exchange(client.request(c::FileRootStage,7,0,0,5,{'O','T','H','E','R'}),c::Busy);client.apply(0,0,c::Busy);check(client.path()==oldpath);
        client.file(4,handle);auto token=client.stage({'O','T','H','E','R'});client.apply(token,0);check((c::get(client.get(),20,4)&3)==2);
        opened=client.file(2,Client::named("marker.bin"));handle=Bytes(opened.begin()+26,opened.end());Bytes read=handle;put32(read,0);put16(read,98);
        auto content=client.file(3,read);check(std::string(content.begin()+26,content.end())=="new");client.file(4,handle);
        client.file(2,Client::named("../SHARE/marker.bin"),NameError);auto owner=Bytes();put32(owner,7);client.file(12,owner,NotWritable);
        client.apply(0,1);auto reserved=client.file(12,owner);Bytes key(reserved.begin()+26,reserved.end());client.apply(0,0,c::Busy);
        client.file(17,key);client.file(18,key);client.apply(0,0);
        token=client.stage({'m','i','s','s','i','n','g'});auto failure=client.apply(token,1,c::PathNotFound);check(c::get(failure,16,4)!=0);
        check(client.path().find("OTHER")!=std::string::npos);check(client.path(true).find("missing")!=std::string::npos);
        check((c::get(client.get(true),20,4)>>16)==c::PathNotFound);check((c::get(client.get(),20,4)&3)==2);
        token=client.stage({'/','a','b','s'});client.apply(token,1,c::PathInvalid);check(client.path(true).empty());check(client.path().find("OTHER")!=std::string::npos);
        token=client.stage({0x81});client.apply(token,1,c::PathEncoding);check(client.path(true).empty());
        token=client.stage({'S','H','A','R','E'});client.exchange(client.request(c::FileRootStage,8,0,0,1,{'x'}),c::NotOwner);
        client.exchange(client.request(c::FileRootStage,7,0,0,1,{'x'}),c::Busy);client.exchange(client.request(c::FileStageCancel,8,token),c::NotOwner);
        client.exchange(client.request(c::FileStageCancel,7,token+1),c::StaleToken);client.exchange(client.request(c::FileStageCancel,7,token));
        client.exchange(client.request(c::FileStageCancel,7,token));
        std::string longrel;for(unsigned i=0;i<80;++i)longrel+="./";longrel+="SHARE";token=client.stage(Bytes(longrel.begin(),longrel.end()));client.apply(token,65535);
        check(client.path()==oldpath);check((c::get(client.get(),20,4)&3)==2);
        auto oversized=client.request(c::FileRootStage,7,0,0,1,Bytes(101,'x'));client.exchange(oversized,c::BadRequest);
        auto midi=client.request(c::FileRootStage,7,0,0,1,{'x'});c::put(midi,8,0x4d49,2);client.exchange(midi,c::BadRequest);
        auto readonly=client.request(c::FileRootStage,7,0,0,1,{'x'});c::put(readonly,4,0,4);client.exchange(readonly,c::BadRequest);
        client.runtime.reset_session();check(client.path()==oldpath);check((c::get(client.get(),20,4)&3)==2);
        {
            Client restart(base);check((c::get(restart.get(),20,4)&3)==2);check(restart.path()==oldpath);
        }
        // Persisted receipt must not deadlock readonly startup: same-root RW
        // escalation is permitted only with no live session or staged path.
        Bytes restart_key;
        {
            Client creator(base);creator.apply(0,1);creator.file(1,{});
            auto receipt=creator.file(12,owner);restart_key=Bytes(receipt.begin()+26,receipt.end());
        }
        {
            Client restarted(base);restarted.file(1,{});check((c::get(restarted.get(),20,4)&3)==2);
            restarted.apply(0,0,c::Busy);restarted.apply(0,65535,c::Busy);
            restarted.exchange(restarted.request(c::FileRootStage,7,0,0,5,{'O','T','H','E','R'}),c::Busy);
            auto open=restarted.file(2,Client::named("marker.bin"));Bytes h(open.begin()+26,open.end());
            restarted.apply(0,1,c::Busy);restarted.file(4,h);
            {
                Root same_root(base+"/SHARE");auto anchor=same_root.open(".",true);RootLock held(*anchor);
                restarted.apply(0,1,c::Busy);check((c::get(restarted.get(),20,4)&3)==2);
                auto still_reserved=restarted.file(16,restart_key);check(still_reserved[42]==1);
            }
            restarted.apply(0,1);check((c::get(restarted.get(),20,4)&3)==3);
            // Current registration policy cleans interrupted receipts. Never
            // pretend the old key still proves a known mutation outcome.
            auto missing_receipt=restarted.file(16,restart_key);check(missing_receipt.size()==58 && missing_receipt[42]==0);restarted.apply(0,0);
            check((c::get(restarted.get(),20,4)&3)==2);
        }
        Bytes failed_restore_key;
        {
            Client creator(base);creator.apply(0,1);creator.file(1,{});
            auto receipt=creator.file(12,owner);failed_restore_key=Bytes(receipt.begin()+26,receipt.end());
        }
        {
            Client damaged(base);damaged.file(1,{});
            const auto manifest=base+"/SHARE/.mz2500-file/manifest.json";
            std::ifstream input(manifest,std::ios::binary);check(bool(input));
            const std::string saved((std::istreambuf_iterator<char>(input)),std::istreambuf_iterator<char>());input.close();
            put(manifest,"invalid journal");damaged.apply(0,1,c::IoError);
            check(!(c::get(damaged.get(),20,4)&2));
            damaged.file(1,{},NotFound);damaged.runtime.reset_session();damaged.file(1,{},NotFound);
            put(manifest,saved);damaged.apply(0,1);check((c::get(damaged.get(),20,4)&3)==3);
            damaged.session=0;damaged.file(1,{});auto missing=damaged.file(16,failed_restore_key);check(missing[42]==0);
            damaged.apply(0,0);
        }
        mkdir_private(base+"/empty-base");Client missing(base+"/empty-base");auto state=missing.get();check(!(c::get(state,20,4)&2));check((c::get(state,20,4)>>16)==c::PathNotFound);
        check(missing.path().find("SHARE")!=std::string::npos);token=missing.stage({'.','.','/','S','H','A','R','E'});missing.apply(token,0);check((c::get(missing.get(),20,4)&3)==2);
        std::puts("PASS root config");std::printf("%u checks\n",checks);return 0;
    }catch(const Error& e){std::fprintf(stderr,"FAIL status=%u checks=%u\n",e.status,checks);return e.status;}
}
