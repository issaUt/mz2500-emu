#ifndef MZ2500_PICO_DEVICE_CONTROL_H
#define MZ2500_PICO_DEVICE_CONTROL_H
#include <array>
#include <cstdint>
#include <functional>
#include <vector>

namespace mzpico { namespace control {
using Bytes=std::vector<uint8_t>;
constexpr uint32_t capability=0x00000200;
constexpr unsigned request_size=28,reply_size=32,max_reply_size=128,max_name_size=96,cache_size=8;
constexpr unsigned max_request_size=128;
enum Operation : uint16_t {Caps=1,PortList=2,ConfigSet=3,ConfigGet=4,LogSet=5,LogGet=6,Status=7,TransportStatus=8,Reconnect=9,EnsureStarted=10,Stop=11,FileConfigRead=12,FileRootStage=13,FileConfigApply=14,FileStageCancel=15};
enum Code : uint16_t {Ok=0,Pending=1,Unsupported=2,BadRequest=3,Busy=4,StaleToken=5,NotOwner=6,Conflict=7,NoPort=8,BackendDown=9,IoError=10,Unknown=11,StaleSnapshot=12,LogUnavailable=13,Exhausted=14,PathNotFound=15,PathDenied=16,PathInvalid=17,PathUnsupported=18,PathEncoding=19};
enum Flag : uint8_t {More=1,SingleFixed=2,NameTruncated=4,BackendReady=8,LogEnabled=16,ListTruncated=32,CliLogBase=64};
enum Capability : uint32_t {CanList=1,CanSelect=2,CanLog=4,FixedOutput=8,CanTransportStatus=16,CanReconnect=32,CanEnsureStarted=64,CanStop=128,CanFileConfig=256};
inline uint32_t get(const Bytes& b,unsigned p,unsigned n){uint32_t v=0;for(unsigned i=0;i<n;++i)v|=uint32_t(b[p+i])<<(i*8);return v;}
inline void put(Bytes& b,unsigned p,uint32_t v,unsigned n){for(unsigned i=0;i<n;++i)b[p+i]=uint8_t(v>>(i*8));}
struct Request {
    uint32_t epoch=0,id=0,owner=0,token=0;uint16_t target=0,operation=0,arg0=0,arg1=0;
    bool read_only()const{return !id && (operation==Caps || operation==ConfigGet || operation==LogGet || operation==Status || operation==TransportStatus || (target==0x4649 && operation==FileConfigRead));}
};
inline bool valid_request_size(const Bytes& b){
    if(b.size()==request_size)return true;
    return b.size()>request_size && b.size()<=max_request_size && get(b,8,2)==0x4649 && get(b,10,2)==FileRootStage;
}
inline bool decode(const Bytes& b,Request& r){
    if(!valid_request_size(b) || b[12]!=1 || b[13] || get(b,14,2))return false;
    r.epoch=get(b,0,4);r.id=get(b,4,4);r.target=uint16_t(get(b,8,2));r.operation=uint16_t(get(b,10,2));
    r.owner=get(b,16,4);r.token=get(b,20,4);r.arg0=uint16_t(get(b,24,2));r.arg1=uint16_t(get(b,26,2));
    return r.epoch && (r.id || r.read_only());
}
inline Bytes response(const Bytes& request,Code code,uint8_t flags=0,uint32_t token=0,uint32_t v0=0,uint32_t v1=0,uint32_t v2=0,const Bytes& name={}){
    if(request.size()<12 || name.size()>max_name_size)return {};
    Bytes out(request.begin(),request.begin()+12);out.resize(reply_size);put(out,12,code,2);out[14]=1;out[15]=flags;
    put(out,16,token,4);put(out,20,v0,4);put(out,24,v1,4);put(out,28,v2,4);out.insert(out.end(),name.begin(),name.end());return out;
}
inline bool valid_reply(const Bytes& request,const Bytes& reply){
    if(!valid_request_size(request) || reply.size()<reply_size || reply.size()>max_reply_size || reply[14]!=1 || (reply[15]&128))return false;
    for(unsigned i=0;i<12;++i)if(request[i]!=reply[i])return false;
    return get(reply,12,2)<=PathEncoding;
}
// Worker-owned only: never replay an evicted control or evict an unfinished one.
class Cache {
    struct Entry {bool used=false;uint64_t serial=0;Bytes request,reply;};
    std::array<Entry,cache_size> entries_;uint32_t epoch_=0,highwater_=0;uint64_t serial_=0;
public:
    uint32_t highwater()const{return highwater_;}
    void reset(uint32_t epoch){for(auto& e:entries_)e=Entry();epoch_=epoch;highwater_=0;serial_=0;}
    template<class Execute> Bytes transact(const Bytes& bytes,Execute execute){
        Request r;if(!decode(bytes,r))return response(bytes,BadRequest);
        if(epoch_!=r.epoch)reset(r.epoch);
        if(r.read_only())return execute(r,bytes);
        for(auto& e:entries_)if(e.used && get(e.request,4,4)==r.id){
            if(e.request!=bytes)return response(bytes,Conflict);
            if(get(e.reply,12,2)==Pending){auto out=execute(r,bytes);if(valid_reply(bytes,out))e.reply=std::move(out);else e.reply=response(bytes,IoError);}
            return e.reply;
        }
        if(r.id<=highwater_)return response(bytes,Unknown);
        Entry* choice=nullptr;
        for(auto& e:entries_){if(!e.used){choice=&e;break;}if(get(e.reply,12,2)!=Pending && (!choice || e.serial<choice->serial))choice=&e;}
        if(!choice)return response(bytes,Exhausted);
        auto out=execute(r,bytes);if(!valid_reply(bytes,out))out=response(bytes,IoError);
        choice->used=true;choice->serial=++serial_;choice->request=bytes;choice->reply=std::move(out);highwater_=r.id;return choice->reply;
    }
};
}}
#endif
