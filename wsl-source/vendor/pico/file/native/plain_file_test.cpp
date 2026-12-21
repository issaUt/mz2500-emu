#include "transaction.h"
#include "text.h"
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <fstream>
#include <iterator>
#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif
using namespace mzfile;
static unsigned checks=0;
static void check(bool value){++checks;if(!value)throw Error(250);}
static Bytes bytes(const std::string& value){return Bytes(value.begin(),value.end());}
static void fails(const std::function<void()>& fn,uint16_t status){
    try{fn();}catch(const Error& e){check(e.status==status);return;}throw Error(251);
}
static void mkdir_private(const std::string& path){
#ifdef _WIN32
    check(_mkdir(path.c_str())==0);
#else
    check(mkdir(path.c_str(),0700)==0);
#endif
}
static bool exists(const std::string& path){std::ifstream f(path,std::ios::binary);return bool(f);}
static Bytes read(const std::string& path){std::ifstream f(path,std::ios::binary);check(bool(f));return Bytes(std::istreambuf_iterator<char>(f),{});}
static void put(const std::string& path,const Bytes& data){std::ofstream f(path,std::ios::binary);check(bool(f));f.write(reinterpret_cast<const char*>(data.data()),data.size());f.close();check(bool(f));}
static void remove_private(const std::string& path){check(std::remove(path.c_str())==0);}
static Json journal(const std::string& root){return parse_json(read(root+"/.mz2500-file/manifest.json"));}
static void idle(const std::string& name){Root root(name);root.unmanaged();++checks;}
static std::string publish(Transactions& tx,const std::string& name,bool release=true){
    auto key=tx.stream_open(7,"plain-test",name);auto payload=bytes("first payload\n");
    check(tx.write(key,0,payload,true)==payload.size());tx.stream_finish(key,unsigned(payload.size()),crc32(payload));
    check(tx.snapshot(key)[16]==4 && tx.snapshot(key)[17]==2);if(release)tx.release(key);return key;
}
static std::string case_root(const std::string& base,const std::string& name){auto root=base+"/"+name;mkdir_private(root);return root;}
class Wire {
    Session session_;uint32_t id_=0,generation_=0;
public:
    Wire(Root& root,Transactions* tx):session_(root,tx){auto r=call(1,{});generation_=u32(r,18);}
    Bytes call(uint16_t op,const Bytes& body,uint16_t status=Ok){
        Bytes frame;put32(frame,1);put32(frame,++id_);put16(frame,0x4649);put16(frame,op);
        frame.insert(frame.end(),{1,0,0,0});put32(frame,generation_);frame.insert(frame.end(),body.begin(),body.end());
        auto reply=session_.process(frame);check(u16(reply,12)==status);return reply;
    }
    Bytes named(const std::string& name){Bytes b;put32(b,7);put16(b,uint16_t(name.size()));auto n=bytes(name);b.insert(b.end(),n.begin(),n.end());return b;}
};
static void units(const std::string& base){
    {
        auto name=case_root(base,"lazy");Root root(name);Transactions tx(root,true);idle(name);
        auto key=tx.reserve(7,"plain-test");auto j=journal(name);check(j.at("version").integer()==2);check(!j.contains("files"));
        check(j.at("records").object.size()==1);tx.abort(key);tx.release(key);idle(name);
        for(unsigned i=0;i<12;++i){auto k=tx.reserve(7,"plain-test");tx.abort(k);tx.release(k);idle(name);}
    }
    {
        auto name=case_root(base,"readonly");put(name+"/sample.obj",bytes("host data"));
        Root root(name);Transactions tx(root,false);auto f=tx.open("sample.obj",false);auto m=tx.metadata(*f,"sample.obj");
        check(m.size()==20 && m[0]==1 && m[5]==0 && u16(m,8)==0 && u16(m,10)==0 && u32(m,12)==9);
        fails([&]{tx.reserve(7,"plain-test");},NotWritable);idle(name);
    }
    {
        auto name=case_root(base,"recreate");Root root(name);Transactions tx(root,true);
        publish(tx,"ls.log");idle(name);remove_private(name+"/ls.log");
        fails([&]{tx.open("ls.log",false);},NotFound);publish(tx,"ls.log");idle(name);
        fails([&]{tx.stream_open(7,"plain-test","ls.log");},Exists);idle(name);
        put(name+"/ls.log",bytes("externally changed"));auto f=tx.open("ls.log",false);check(f->read(0,98)==bytes("externally changed"));f.reset();
        check(std::rename((name+"/ls.log").c_str(),(name+"/previous.log").c_str())==0);
        put(name+"/ls.log",bytes("replacement"));f=tx.open("ls.log",false);check(f->read(0,98)==bytes("replacement"));f.reset();
        fails([&]{tx.stream_open(7,"plain-test","ls.log");},Exists);idle(name);
    }
    {
        auto name=case_root(base,"owner");Root root(name);Transactions tx(root,true);
        publish(tx,"completed.log",false);tx.abort_owner(8,"plain-test");check(journal(name).at("records").object.size()==1);
        tx.abort_owner(7,"other-scope");check(journal(name).at("records").object.size()==1);
        tx.abort_owner(7,"plain-test");idle(name);
        auto key=tx.stream_open(7,"plain-test","aborted.log");tx.write(key,0,bytes("partial"),true);
        tx.abort_owner(7,"plain-test");idle(name);fails([&]{root.open("aborted.log",false);},NotFound);
    }
    {
        auto name=case_root(base,"publish-race");Root root(name);Transactions tx(root,true,[&](const std::string& phase){
            if(phase=="prepared")put(name+"/race.log",bytes("do not replace"));});
        fails([&]{publish(tx,"race.log");},Exists);
        auto j=journal(name);check(j.at("records").object.size()==1);auto key=j.at("records").object.begin()->first;
        tx.release(key);idle(name);check(read(name+"/race.log")==bytes("do not replace"));
    }
    {
        auto name=case_root(base,"unknown");Root root(name);Transactions tx(root,true);auto key=tx.reserve(7,"plain-test");
        put(name+"/.mz2500-file/foreign.data",bytes("preserve unknown"));tx.abort(key);
        fails([&]{tx.release(key);},RecoveryRequired);check(read(name+"/.mz2500-file/foreign.data")==bytes("preserve unknown"));
        check(exists(name+"/.mz2500-file/manifest.json"));
    }
    {
        auto name=case_root(base,"inprocess-lock");Root root(name);Transactions tx(root,true);
        fails([&]{Root second(name);Transactions other(second,true);},Full);idle(name);
    }
    {
        auto name=case_root(base,"legacy");mkdir_private(name+"/.mz2500-file");
        put(name+"/.mz2500-file-root",bytes("MZFILE1\n11111111111111111111111111111111\n"));
        put(name+"/.mz2500-file/manifest.json",bytes("{\"version\":1,\"root\":\"11111111111111111111111111111111\",\"records\":{},\"files\":{\"ls.log\":{\"obsolete\":true}}}"));
        auto before=read(name+"/.mz2500-file/manifest.json");put(name+"/ls.log",bytes("plain host data"));
        {Root root(name);Transactions tx(root,false);check(tx.open("ls.log",false)->read(0,98)==bytes("plain host data"));}
        fails([&]{Root root(name);Transactions tx(root,true);},RecoveryRequired);check(before==read(name+"/.mz2500-file/manifest.json"));
    }
    {
        auto name=case_root(base,"manifest-temp");mkdir_private(name+"/.mz2500-file");
        auto temp=name+"/.mz2500-file/manifest-11111111111111111111111111111111.tmp";put(temp,bytes("interrupted journal save"));
        {Root root(name);Transactions tx(root,false);check(exists(temp));}
        {Root root(name);Transactions tx(root,true);idle(name);}
    }
    {
        auto name=case_root(base,"metadata-free");Root root(name);Transactions tx(root,true);auto key=tx.reserve(7,"plain-test");
        Bytes meta{1,1,0,0,0,0x80,0x23,0x81};put32(meta,3);put32(meta,0);tx.begin(key,7,"plain-test",3,meta,"program.obj");
        auto j=journal(name);check(!j.contains("files"));check(!j.at("records").at(key).contains("metadata"));
        check(!j.at("records").at(key).contains("metadata_state"));tx.write(key,0,bytes("abc"));tx.commit(key,crc32(bytes("abc")));
        check(tx.snapshot(key)[17]==2);tx.release(key);idle(name);
        auto f=tx.open("program.obj",false);auto m=tx.metadata(*f,"program.obj");check(m[5]==0 && u16(m,8)==0 && u16(m,10)==0);
    }
    {
        auto name=case_root(base,"wrong-root-id");
        {Root root(name);Transactions tx(root,true);tx.reserve(7,"plain-test");}
        auto j=journal(name);j["root_identity"].array[1]=Json::number(j.at("root_identity").array[1].integer()+1);
        auto encoded=encode_json(j);put(name+"/.mz2500-file/manifest.json",encoded);
        fails([&]{Root root(name);Transactions tx(root,true);},RecoveryRequired);
        check(read(name+"/.mz2500-file/manifest.json")==encoded);
    }
    {
        auto name=case_root(base,"wire");put(name+"/sample.obj",bytes("host contents"));Root root(name);Transactions tx(root,true);Wire wire(root,&tx);
        auto r=wire.call(2,wire.named("sample.obj"));Bytes handle(r.begin()+26,r.end());check(handle.size()==8);
        r=wire.call(20,handle);check(u16(r,16)==20 && r[26]==1 && r[31]==0 && u32(r,38)==13);
        Bytes request=handle;put32(request,0);put16(request,98);r=wire.call(3,request);check(Bytes(r.begin()+26,r.end())==bytes("host contents"));
        wire.call(4,handle);wire.call(3,request,BadHandle);
        wire.call(33,wire.named("sample.obj"));wire.call(34,wire.named("dest"));Bytes owner;put32(owner,7);wire.call(9,owner);
        Bytes policy=owner;policy.insert(policy.end(),{3,0,0,0,1,0,0,0,0,0,0,0});put32(policy,13);put32(policy,0);put32(policy,0);
        check(policy.size()==28);wire.call(31,policy,BadOwner);idle(name);
        r=wire.call(2,wire.named("sample.obj"));handle=Bytes(r.begin()+26,r.end());request=handle;put32(request,0);put16(request,98);
        put(name+"/sample.obj",bytes("changed during transfer"));wire.call(3,request,Conflict);wire.call(4,handle);idle(name);
    }
    {
        auto name=case_root(base,"forced-policy");Root root(name);Wire wire(root,nullptr);
        check(cp932_encode(u8"\u66F2")==unhex("8bc8"));
        const std::string suffixes[]={"", ".OBJ", ".BTX", ".BSD", ".BRD"};
        auto policy=[&](const std::string& source,const std::string& target,uint8_t flags,uint8_t kind,const std::string& expected){
            auto named=[](const std::string& text){auto n=cp932_encode(text);Bytes b;put32(b,7);put16(b,uint16_t(n.size()));b.insert(b.end(),n.begin(),n.end());return b;};
            wire.call(33,named(source));wire.call(34,named(target));
            Bytes body(28,0);body[0]=7;body[4]=flags;body[5]=kind;body[8]=1;body[16]=32;body[25]=0x40;body[27]=0x40;
            auto result=wire.call(31,body);check(result[27]==kind);check(u16(result,30)==0x4000 && u16(result,32)==0x4000);
            auto encoded=cp932_encode(expected);check(u16(result,42)==encoded.size());check(Bytes(result.begin()+44,result.end())==encoded);
        };
        for(uint8_t kind=1;kind<=4;++kind){
            auto suffix=suffixes[kind];
            policy("HOGE"+suffix,"HD4:/HOGE"+suffix,5,kind,"HD4:/HOGE");
            std::string lower=suffix;for(auto& c:lower)if(c>='A' && c<='Z')c=char(c+32);
            policy("HOGE"+lower,"HOGE"+lower,5,kind,"HOGE");
            policy("SONG.MSQ"+suffix,"SONG.MSQ"+suffix,5,kind,"SONG.MSQ");
            policy("HOGE.BIN","HOGE.BIN",5,kind,"HOGE.BIN");
            auto other=suffixes[kind==4?1:kind+1];policy("HOGE"+other,"HOGE"+other,5,kind,"HOGE"+other);
            policy("HOGE"+suffix,"EXPLICIT"+suffix,1,kind,"EXPLICIT"+suffix);
            policy("HOGE"+suffix,"HOGE"+suffix,6,kind,"HOGE"+suffix+suffix);
            policy(u8"\u66F2"+suffix,u8"\u66F2"+suffix,5,kind,u8"\u66F2");
        }
        idle(name);
    }
    {
        auto name=case_root(base,"mutation");Root root(name);Transactions tx(root,true);publish(tx,"source.obj");
        publish(tx,"dest.obj");remove_private(name+"/dest.obj");auto key=tx.reserve(7,"plain-test");std::string dst="dest.obj";
        tx.mutate(key,7,"plain-test","source.obj",&dst);check(tx.snapshot(key)[16]==4);tx.release(key);idle(name);
        check(read(name+"/dest.obj")==bytes("first payload\n"));fails([&]{tx.open("source.obj",false);},NotFound);
        key=tx.reserve(7,"plain-test");tx.mutate(key,7,"plain-test",dst,nullptr);tx.release(key);idle(name);check(!exists(name+"/dest.obj"));
    }
#ifdef _WIN32
    {
        auto name=case_root(base,"denied");Root root(name);Transactions tx(root,true);put(name+"/held.log",bytes("preserve"));
        auto h=CreateFileA((name+"/held.log").c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,0,nullptr);check(h!=INVALID_HANDLE_VALUE);
        fails([&]{tx.stream_open(7,"plain-test","held.log");},Denied);CloseHandle(h);idle(name);
        check(CreateHardLinkA((name+"/alias.log").c_str(),(name+"/held.log").c_str(),nullptr)!=0);
        fails([&]{tx.open("alias.log",false);},Denied);fails([&]{tx.stream_open(7,"plain-test","alias.log");},Denied);idle(name);
    }
#endif
}
int main(int argc,char** argv){
    try{
        require(argc==3);const std::string root=argv[1],action=argv[2];
        require(root.find("file-fixtures")!=std::string::npos,Denied);
        if(action=="units")units(root);
        else if(action=="hold"){Root r(root);Transactions tx(r,true);std::puts("READY");std::fflush(stdout);std::getchar();}
        else if(action=="probe"){Root r(root);Transactions tx(r,true);idle(root);}
        else if(action=="write"){Root r(root);Transactions tx(r,true);publish(tx,"ls.log");idle(root);}
        else if(action.compare(0,6,"crash:")==0){Root r(root);Transactions tx(r,true,[&](const std::string& phase){if(action=="crash:"+phase)std::_Exit(77);});publish(tx,"crash.log");}
        else if(action.compare(0,9,"mutcrash:")==0){
            auto at=action.find(':',9);require(at!=std::string::npos);auto kind=action.substr(9,at-9),stop=action.substr(at+1);
            put(root+"/source.obj",bytes("mutation original\n"));Root r(root);
            Transactions tx(r,true,[&](const std::string& phase){if(phase==stop)std::_Exit(77);});
            auto key=tx.reserve(7,"plain-test");std::string dst="dest.obj";tx.mutate(key,7,"plain-test","source.obj",kind=="move"?&dst:nullptr);
        }
        else if(action=="recover-mutation"){
            Root r(root);Transactions tx(r,true);idle(root);
            for(const char* name:{"source.obj","dest.obj"})if(exists(root+"/"+name))check(read(root+"/"+name)==bytes("mutation original\n"));
        }
        else if(action=="corrupt-removed"){
            auto j=journal(root);check(j.at("records").object.size()==1);auto key=j.at("records").object.begin()->first;
            put(root+"/.mz2500-file/"+key+".removed",bytes("preserve uncertain original"));
        }
        else if(action=="recover-uncertain"){
            Root r(root);Transactions tx(r,true);auto j=journal(root);check(j.at("records").object.size()==1);
            auto key=j.at("records").object.begin()->first;check(tx.snapshot(key)[16]==7);
            check(read(root+"/.mz2500-file/"+key+".removed")==bytes("preserve uncertain original"));
            fails([&]{tx.reserve(7,"plain-test");},Full);
        }
        else if(action=="recover"){
            Root r(root);Transactions tx(r,true);idle(root);
            if(exists(root+"/crash.log"))check(tx.open("crash.log",false)->read(0,98)==bytes("first payload\n"));
        }else throw Error(BadRequest);
        std::printf("PASS %u checks\n",checks);return 0;
    }catch(const Error& e){std::fprintf(stderr,"FAIL status=%u checks=%u\n",e.status,checks);return e.status;}
}
