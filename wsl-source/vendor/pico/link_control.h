#ifndef MZ2500_PICO_LINK_CONTROL_H
#define MZ2500_PICO_LINK_CONTROL_H
#include "link_status.h"
namespace mzpico { namespace control {
// VM-owned control/cache. Persistent settings belong to the virtual device,
// not to a particular child process or guest player.
class LinkControl {
    Cache cache_;LinkSettings settings_;unsigned startup_delay_=100;
    Bytes active_;uint16_t operation_=0;bool base_=false;
    uint32_t next_snapshot_=1,public_snapshot_=0,child_snapshot_=0;
    uint8_t flags(const LinkSnapshot& s)const{return uint8_t((s.state==Ready?BackendReady:0)|((base_ || settings_.log)?LogEnabled:0)|(base_?CliLogBase:0));}
public:
    explicit LinkControl(unsigned delay=100,bool base=false):startup_delay_(delay),base_(base){settings_.delay=uint16_t(delay);}
    bool blocked()const{return !active_.empty();}
    const LinkSettings& settings()const{return settings_;}
    void reset(unsigned delay){startup_delay_=delay;settings_=LinkSettings();settings_.delay=uint16_t(delay);active_.clear();operation_=0;cache_.reset(0);next_snapshot_=1;public_snapshot_=child_snapshot_=0;}
    template<class Transport,class Forward,class Boundary> Bytes manage(Transport& transport,const Bytes& bytes,uint32_t features,bool busy,Forward forward,Boundary boundary){
        auto reply=cache_.transact(bytes,[&](const Request& r,const Bytes& request){
            transport.epoch(r.epoch);
            LinkSnapshot s;if(!transport.snapshot(s))return response(request,Pending);
            const auto f=flags(s);
            auto result=[&](Code code,uint32_t a=0,uint32_t b=0,uint32_t c=0){return response(request,code,f,0,a,b,c);};
            if(r.operation==Caps){
                if(r.owner || r.token || r.arg0 || r.arg1)return result(BadRequest);
                return result(Ok,features|CanTransportStatus|CanReconnect|CanEnsureStarted|CanStop,32,max_name_size);
            }
            if(r.operation==Status || r.operation==ConfigGet || r.operation==LogGet || (r.operation>=TransportStatus && r.operation<=Stop)){
                if(r.owner || r.token || r.arg0 || r.arg1)return result(BadRequest);
                if(r.operation==Status)return result(Ok,cache_.highwater(),settings_.port,base_ || settings_.log);
                if(r.operation==ConfigGet){if(!(features&CanSelect))return result(Unsupported);return result(Ok,settings_.port,settings_.delay,s.generation);}
                if(r.operation==LogGet)return result(Ok,settings_.log,base_ || settings_.log,1);
                if(r.operation==TransportStatus)return link_response(request,Ok,s,f);
                if(r.operation>Stop)return result(Unsupported);
                if(!active_.empty() && active_!=request)return link_response(request,Busy,s,f);
                if(active_==request){
                    if((operation_==Stop && (s.state==Stopped || s.state==NotStarted)) || (operation_!=Stop && s.state==Ready)){
                        active_.clear();operation_=0;return link_response(request,Ok,s,f);
                    }
                    if(s.state==Failed || s.stage==TimeoutStage){active_.clear();operation_=0;return link_response(request,s.stage==TimeoutStage?Unknown:BackendDown,s,f);}
                    return link_response(request,Pending,s,f);
                }
                if(busy)return link_response(request,Busy,s,f);
                const auto code=transport.lifecycle(r.operation);
                if(code==Pending){active_=request;operation_=r.operation;public_snapshot_=child_snapshot_=0;boundary();}
                transport.snapshot(s);return link_response(request,code,s,flags(s));
            }
            if(blocked())return result(Busy);
            const bool file_config=r.target==0x4649 && (features&CanFileConfig) && r.operation>=FileConfigRead && r.operation<=FileStageCancel;
            if(r.operation!=PortList && r.operation!=ConfigSet && r.operation!=LogSet && !file_config)return result(Unsupported);
            if(file_config && busy && (r.operation==FileRootStage || r.operation==FileConfigApply))return result(Busy);
            if(r.operation==PortList && r.token && (!public_snapshot_ || r.token!=public_snapshot_))return result(StaleSnapshot);
            const auto ready=transport.lifecycle(EnsureStarted);
            if(ready!=Ok)return result(ready);
            auto child_request=request;if(r.operation==PortList && r.token)put(child_request,20,child_snapshot_,4);
            auto reply=forward(child_request);
            if(valid_reply(request,reply) && get(reply,12,2)==Ok){
                if(r.operation==PortList){
                    if(!r.token){if(!next_snapshot_)return result(Exhausted);public_snapshot_=next_snapshot_++;child_snapshot_=get(reply,16,4);}
                    put(reply,16,public_snapshot_,4);
                }
                if(r.operation==ConfigSet){settings_.port=uint16_t(get(reply,20,4));settings_.delay=uint16_t(get(reply,24,4));}
                if(r.operation==LogSet)settings_.log=get(reply,20,4)!=0;
                transport.remember(settings_);
            }
            return reply;
        });
        if(bytes.size()==request_size && get(bytes,10,2)>=TransportStatus && get(bytes,10,2)<=Stop)reply.resize(48);
        return reply;
    }
};
}}
#endif
