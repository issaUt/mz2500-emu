#ifndef MZ2500_PICO_CONTROL_BACKEND_H
#define MZ2500_PICO_CONTROL_BACKEND_H
#include "device_control.h"
#include <algorithm>
#include <string>
namespace mzpico { namespace control {
struct Destination {uint16_t port=0;std::string name;};
struct Hooks {
    std::function<std::vector<Destination>()> list;
    std::function<Code(uint16_t)> select;
    std::function<Code(uint16_t)> set_delay;
    std::function<bool()> idle,ready;
    std::function<uint32_t()> generation;
    std::function<unsigned()> delay;
    std::function<bool(bool)> logging;
    uint32_t capabilities=0;
    std::function<Bytes(const Request&,const Bytes&)> extension;
};
// Helper-thread owned. No VM calls, unbounded queues, or payload logging.
class Backend {
    Cache cache_;Hooks hooks_;uint16_t target_;bool base_,fixed_,list_truncated_=false,guest_log_=false;
    uint32_t epoch_=0,next_token_=1,snapshot_=0;uint16_t port_=0,startup_delay_=0;
    std::vector<Destination> destinations_;
    bool idle()const{return !hooks_.idle || hooks_.idle();}
    bool log_on()const{return base_ || guest_log_;}
    bool apply_log(){return !hooks_.logging || hooks_.logging(log_on());}
    uint8_t flags()const{return uint8_t((fixed_?SingleFixed:0)|(hooks_.ready && hooks_.ready()?BackendReady:0)|(log_on()?LogEnabled:0)|(base_?CliLogBase:0));}
    uint32_t token(){if(!next_token_)return 0;return next_token_++;}
    uint32_t generation()const{return hooks_.generation?hooks_.generation():0;}
    Bytes execute(const Request& r,const Bytes& b){
        auto reply=[&](Code code,uint32_t t=0,uint32_t v0=0,uint32_t v1=0,uint32_t v2=0){return response(b,code,flags(),t,v0,v1,v2);};
        if(r.target!=target_)return reply(Unsupported);
        if(r.operation==Caps){
            if(r.owner || r.token || r.arg0 || r.arg1)return reply(BadRequest);
            return reply(Ok,0,hooks_.capabilities|uint32_t(CanLog)|((hooks_.list && hooks_.select)?uint32_t(CanList|CanSelect):0)|(fixed_?uint32_t(FixedOutput):0),fixed_?1:32,max_name_size);
        }
        if(r.operation==Status){
            if(r.arg0 || r.arg1)return reply(BadRequest);
            if(r.token || r.owner)return reply(BadRequest);
            return reply(Ok,0,cache_.highwater(),port_,log_on());
        }
        if(r.operation==PortList){
            if(!hooks_.list)return reply(Unsupported);
            if(r.owner || r.arg1)return reply(BadRequest);
            if(!r.token){
                if(r.arg0)return reply(BadRequest);
                if(!idle())return reply(Busy);
                auto values=hooks_.list();list_truncated_=values.size()>32;if(values.size()>32)values.resize(32);
                auto fresh=token();if(!fresh)return reply(Exhausted);destinations_=std::move(values);snapshot_=fresh;
            }else if(!snapshot_ || r.token!=snapshot_)return reply(StaleSnapshot);
            const auto cursor=unsigned(r.arg0);if(cursor>destinations_.size())return reply(BadRequest);
            uint8_t extra=list_truncated_?ListTruncated:0;
            if(cursor==destinations_.size())return response(b,Ok,uint8_t(flags()|extra),snapshot_,UINT32_MAX,0,UINT32_MAX);
            const auto& item=destinations_[cursor];unsigned size=unsigned(item.name.size());
            if(size>max_name_size){size=max_name_size;while(size && (uint8_t(item.name[size])&0xc0)==0x80)--size;extra|=NameTruncated;}
            const auto next=cursor+1<destinations_.size()?cursor+1:UINT32_MAX;if(next!=UINT32_MAX)extra|=More;
            return response(b,Ok,uint8_t(flags()|extra),snapshot_,item.port,size,next,Bytes(item.name.begin(),item.name.begin()+size));
        }
        if(r.operation==ConfigGet){
            if(!hooks_.select)return reply(Unsupported);
            if(r.owner || r.token || r.arg0 || r.arg1)return reply(BadRequest);
            return reply(Ok,0,port_,hooks_.delay?hooks_.delay():0,generation());
        }
        if(r.operation==ConfigSet){
            if(!hooks_.select)return reply(Unsupported);
            if(r.owner || r.token || (r.arg0!=65535 && r.arg0>=4096) || (r.arg1!=65535 && r.arg1>500))return reply(BadRequest);
            if(r.arg1!=65535 && !hooks_.set_delay)return reply(Unsupported);
            if(!idle())return reply(Busy);
            if(r.arg0!=65535 && snapshot_ && hooks_.list && !fixed_){
                auto current=hooks_.list();if(current.size()>32)current.resize(32);
                if(current.size()!=destinations_.size())return reply(StaleSnapshot);
                for(std::size_t i=0;i<current.size();++i)if(current[i].port!=destinations_[i].port || current[i].name!=destinations_[i].name)return reply(StaleSnapshot);
            }
            const uint16_t effective=fixed_?0:(r.arg0==65535?port_:r.arg0);const auto code=hooks_.select(effective);if(code!=Ok)return reply(code);
            port_=effective;
            if(r.arg1!=65535){const auto changed=hooks_.set_delay(r.arg1);if(changed!=Ok)return reply(Unknown,0,port_,hooks_.delay?hooks_.delay():0,generation());}
            return reply(Ok,0,effective,hooks_.delay?hooks_.delay():0,generation());
        }
        if(r.operation==LogSet){
            if(r.owner || r.token || r.arg0>1 || r.arg1)return reply(BadRequest);
            const bool prior=guest_log_;guest_log_=r.arg0!=0;
            if(!apply_log()){guest_log_=prior;apply_log();return reply(LogUnavailable);}
            return reply(Ok,0,guest_log_,log_on(),1);
        }
        if(r.operation==LogGet){
            if(r.owner || r.token || r.arg0 || r.arg1)return reply(BadRequest);
            return reply(Ok,0,guest_log_,log_on(),1);
        }
        return hooks_.extension?hooks_.extension(r,b):reply(Unsupported);
    }
public:
    Backend(uint16_t target,const Hooks& hooks,bool base=false,bool fixed=false):hooks_(hooks),target_(target),base_(base),fixed_(fixed){startup_delay_=uint16_t(hooks_.delay?hooks_.delay():0);apply_log();}
    void restore(uint16_t port,bool log,uint16_t startup_delay){port_=port;guest_log_=log;startup_delay_=startup_delay;apply_log();}
    void reset(uint32_t epoch){
        epoch_=epoch;cache_.reset(epoch);snapshot_=0;destinations_.clear();guest_log_=false;apply_log();
        if(port_ && hooks_.select && idle()){if(hooks_.select(0)==Ok)port_=0;}
        if(hooks_.set_delay && idle())hooks_.set_delay(startup_delay_);
    }
    Bytes transact(const Bytes& bytes){Request r;if(!decode(bytes,r))return response(bytes,BadRequest);if(!epoch_){epoch_=r.epoch;cache_.reset(r.epoch);}else if(epoch_!=r.epoch)reset(r.epoch);return cache_.transact(bytes,[&](const Request& request,const Bytes& b){return execute(request,b);});}
};
}}
#endif
