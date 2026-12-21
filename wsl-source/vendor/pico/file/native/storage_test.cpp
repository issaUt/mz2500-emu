#include "storage.h"
#include "transaction.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>

using namespace mzfile;
static unsigned checks=0;
static void check(bool b){++checks;if(!b)throw Error(255);}
static Bytes bytes(const std::string& s){return Bytes(s.begin(),s.end());}
static void fails(const std::function<void()>& f,uint16_t status=RecoveryRequired){
    try{f();}catch(const Error& e){check(e.status==status);return;}throw Error(254);
}
static std::string sha(const Bytes& b){Sha256 h;h.update(b);return h.finish();}
static void unit(){
    check(sha({})=="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    check(sha(bytes("abc"))=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    check(sha(bytes("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"))=="248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    Sha256 million;for(int i=0;i<1000;++i)million.update(Bytes(1000,'a'));
    check(million.finish()=="cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    check(crc32(bytes("123456789"))==0xcbf43926);check(crc32({})==0);
    check(crc32(bytes("456789"),crc32(bytes("123")))==0xcbf43926);
    for(unsigned count=0;count<300;++count){Bytes b(count);for(size_t i=0;i<b.size();++i)b[i]=uint8_t(i*23);
        Sha256 split;uint32_t crc=0;for(size_t i=0;i<b.size();++i){Bytes one{b[i]};split.update(one);crc=crc32(one,crc);}
        check(split.finish()==sha(b));check(crc==crc32(b));}
    const std::string json="{\"root\":\"abc\",\"id\":18446744073709551615,\"expires\":1700000000.123,\"j\":\"\\u65e5\\u672c\\ud83d\\ude00\",\"x\":[null,true,false,-2,1.25e+2]}";
    auto parsed=parse_json(bytes(json));check(parsed.at("id").integer()==std::numeric_limits<uint64_t>::max());
    auto encoded=encode_json(parsed);check(encode_json(parse_json(encoded))==encoded);
    check(parsed.at("j").string()=="\xe6\x97\xa5\xe6\x9c\xac\xf0\x9f\x98\x80");
    check(parsed.at("x").array[1].boolean());check(!parsed.at("x").array[2].boolean());
    for(auto s:{"", "{", "[", "{\"a\":1,\"a\":2}", "01", "-", "1.", "NaN", "Infinity", "1e", "[1,]", "{\"a\":0,}",
        "true false", "\"\\ud800\"", "\"\\udc00\"", "\"\\ud800\\u0041\"", "\"\\x20\"", "{false:0}", "\"\n\""})
        fails([&]{parse_json(bytes(s));});
    for(const Bytes& b: {Bytes{'"',0xc0,0x80,'"'},Bytes{'"',0xed,0xa0,0x80,'"'},Bytes{'"',0xf4,0x90,0x80,0x80,'"'}})
        fails([&]{parse_json(b);});
    fails([&]{parse_json(Bytes(4194305,' '));});
    fails([&]{parse_json(bytes(std::string(34,'[')+std::string(34,']')));});
    fails([&]{parse_json(bytes("18446744073709551616")).integer();});
    fails([&]{parse_json(bytes("-1")).integer();});
    fails([&]{parsed.at("missing");});
    for(unsigned n=0;n<10000;++n){uint32_t value=n*2654435761u;
        auto v=Json::number(value);check(parse_json(encode_json(v)).integer()==value);}
    // Deterministic malformed-input exercise, including embedded NUL and bad UTF-8.
    uint32_t seed=17;
    for(unsigned n=0;n<10000;++n){Bytes b(n%128);for(auto& c:b){seed=seed*1664525+1013904223;c=uint8_t(seed>>24);}
        try{auto v=parse_json(b);check(encode_json(parse_json(encode_json(v)))==encode_json(v));}
        catch(const Error& e){check(e.status==RecoveryRequired);}}
}
static void probe(const std::string& root,const std::string& action){
    Root r(root);
    if(action.compare(0,13,"stream-crash:")==0){
        const auto phase=action.substr(13);
        Transactions t(r,true,[&](const std::string& current){if(current==phase)std::_Exit(77);});
        auto key=t.stream_open(7,"stream-crash","stream.log");
        Bytes payload(1003);for(size_t i=0;i<payload.size();++i)payload[i]=uint8_t(i*17);
        for(unsigned at=0;at<payload.size();){auto end=std::min<size_t>(payload.size(),at+98);
            t.write(key,at,Bytes(payload.begin()+at,payload.begin()+end),true);at=unsigned(end);}
        t.stream_finish(key,unsigned(payload.size()),crc32(payload));throw Error(252);
    }
    if(action.compare(0,10,"mut-crash:")==0){
        auto split=action.find(':',10);require(split!=std::string::npos);auto kind=action.substr(10,split-10),phase=action.substr(split+1);
        Transactions t(r,true,[&](const std::string& current){if(current==phase)std::_Exit(77);});
        auto key=t.reserve(7,"mutation");std::string dst="dest.obj";t.mutate(key,7,"mutation","source.obj",kind=="move"?&dst:nullptr);
        throw Error(252);
    }
    if(action=="tx-slots"){
        Transactions t(r,true);std::vector<std::string> keys;
        for(unsigned i=0;i<8;++i){auto k=t.reserve(7,"slots");t.abort(k);keys.push_back(k);}
        fails([&]{t.reserve(7,"slots");},Full);for(const auto& k:keys)check(t.snapshot(k)[16]==5);
        for(const auto& k:keys)t.release(k);
        auto k=t.reserve(7,"slots");check(t.snapshot(k)[16]==1);t.abort(k);t.release(k);return;
    }
    if(action.compare(0,10,"tx-resume:")==0){
        auto key=action.substr(10);Transactions t(r,true);check(t.snapshot(key)[16]==0);r.unmanaged();return;
    }
    if(action=="tx-write" || action.compare(0,9,"tx-crash:")==0){
        const std::string scope="unit-test-scope";
        Transactions t(r,true,[&](const std::string& phase){if(action=="tx-crash:"+phase)std::_Exit(77);});
        Bytes payload(1003);for(size_t i=0;i<payload.size();++i)payload[i]=uint8_t(i*17);
        Bytes m{1,1,0,0,0x00,0x80,0x23,0x81};put32(m,uint32_t(payload.size()));put32(m,0);
        auto key=t.reserve(7,scope);fails([&]{t.reserve(8,scope);},Full);
        fails([&]{t.begin(key,8,scope,uint32_t(payload.size()),m,"native.obj");},BadOwner);
        t.begin(key,7,scope,uint32_t(payload.size()),m,"native.obj");
        fails([&]{t.commit(key,0);},Incomplete);
        uint32_t at=0;while(at<payload.size()){auto end=std::min<size_t>(payload.size(),at+98);
            check(t.write(key,at,Bytes(payload.begin()+at,payload.begin()+end))==end);at=uint32_t(end);}
        t.commit(key,crc32(payload));auto s=t.snapshot(key);check(s[16]==4 && s[17]==2 && u16(s,18)==3);
        auto f=r.open("native.obj",false);check(t.metadata(*f,"native.obj")==Bytes({1,0,0,0,1,0,0,0,0,0,0,0,0xeb,0x03,0,0,0,0,0,0}));
        f.reset();t.release(key);auto unknown=unhex(key);unknown.resize(32,0);check(t.snapshot(key)==unknown);
        auto aborted=t.reserve(7,scope);t.abort(aborted);check(t.snapshot(aborted)[16]==5);t.release(aborted);
        auto wrong=t.reserve(7,scope);t.begin(wrong,7,scope,1,Bytes{1,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0},"wrong.bin");
        t.write(wrong,0,Bytes{'x'});fails([&]{t.commit(wrong,0);},Conflict);check(t.snapshot(wrong)[16]==6);t.release(wrong);
        fails([&]{r.open("wrong.bin",false);},NotFound);return;
    }
    if(action=="tx-read" || action=="tx-recover"){
        Transactions t(r,action=="tx-recover");
        auto dir=r.open(".",true);Entry e;
        while(dir->next(e)){if(e.info.kind!=1)continue;auto name=std::string(e.name.begin(),e.name.end());
            auto f=r.open(name,false);auto m=t.metadata(*f,name);check(m.size()==20);}
        return;
    }
    if(action=="create"){
        Writer w(r,true);check(w.data.at("records").object.empty());auto key=std::string(32,'1');
        auto f=w.temporary(key,true);auto id=f->identity();f->write(0,bytes("hello native\n"));f->flush();
        check(f->info().size==13);check(digest(*f).sha==sha(bytes("hello native\n")));
        f->write(13,bytes("unacknowledged"));f->truncate(13);check(f->info().size==13);f.reset();
        bool renamed=false;w.publish(key,"native.txt",renamed);check(renamed);
        auto saved=r.open("native.txt",false);check(saved->identity()==id);check(saved->read(0,100)==bytes("hello native\n"));saved.reset();
        f=w.temporary(key,true);f->write(0,bytes("DO NOT REPLACE"));f->flush();f.reset();renamed=false;
        fails([&]{w.publish(key,"native.txt",renamed);},Exists);check(!renamed);
        check(r.open("native.txt",false)->read(0,100)==bytes("hello native\n"));w.cleanup(key);w.cleanup(key);
        Json record(Json::Object);record["id"]=Json::number(std::numeric_limits<uint64_t>::max());
        record["nested"]=Json("\xe6\x97\xa5\xe6\x9c\xac");w.data["probe"]=record;
        Json reserved(Json::Object);reserved["state"]=Json::number(1);reserved["owner"]=Json::number(7);reserved["scope"]=Json("writer-test");
        for(const char* field:{"accepted","expected","status"})reserved[field]=Json::number(0);
        reserved["published"]=Json::boolean(false);reserved["cleanup"]=Json::boolean(true);reserved["expires"]=Json::number(0xffffffffu);
        w.data["records"][key]=reserved;w.save();fails([&]{Writer second(r,true);},Full);
    }else if(action=="reopen"){
        Writer w(r,false);check(w.data.at("probe").at("id").integer()==std::numeric_limits<uint64_t>::max());
        check(w.data.at("probe").at("nested").string()=="\xe6\x97\xa5\xe6\x9c\xac");fails([&]{w.save();},NotWritable);
    }else if(action=="roundtrip"){
        Writer w(r,true);check(w.data.at("probe").at("id").integer()==std::numeric_limits<uint64_t>::max());
        w.data["native_roundtrip"]=Json::boolean(true);w.save();
    }else if(action=="open") {Writer w(r,false);}
    else throw Error(BadRequest);
}
int main(int argc,char** argv){
    try{if(argc==1)unit();else {require(argc==3);probe(argv[1],argv[2]);}
        std::printf("PASS %u checks\n",checks);return 0;
    }catch(const Error& e){std::fprintf(stderr,"FAIL status=%u checks=%u\n",e.status,checks);return e.status?e.status:1;}
    catch(...){std::fprintf(stderr,"FAIL unexpected exception\n");return 253;}
}
