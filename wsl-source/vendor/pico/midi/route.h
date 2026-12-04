#ifndef MZ2500_MIDI_HOST_ROUTE_H
#define MZ2500_MIDI_HOST_ROUTE_H
#include "process_client.h"
#include "link_driver.h"
#include "../link_supervisor.h"
#ifndef _WIN32
#include "../midi_backend.h"
#endif
namespace mzpico { namespace midi_host {
class Route {
    control::LinkSupervisor<LinkDriver> native_;
#ifndef _WIN32
    MidiBackend legacy_;
    bool external_=false;
#endif
public:
    bool failed()const{return native_.failed();}
    bool snapshot(control::LinkSnapshot& out)const{return native_.snapshot(out);}
    control::Code lifecycle(uint16_t operation){return native_.lifecycle(operation);}
    void remember(const control::LinkSettings& settings){native_.remember(settings);}
    void epoch(uint32_t value){native_.epoch(value);}
    std::vector<uint8_t> manage(const std::vector<uint8_t>& request){return native_.manage(request);}
    unsigned reserved()const{return native_.busy()?1u:0u;}
    bool open_native(unsigned slot,const std::vector<std::string>& args,Profile profile,unsigned delay){return native_.prepare([&](LinkDriver& d){d.configure(slot,args,profile,delay);},delay);}
    bool open_legacy(unsigned port){
#ifndef _WIN32
        external_=true;return legacy_.open(port);
#else
        (void)port;return false;
#endif
    }
    void reset_session(uint32_t device_epoch=0){
#ifndef _WIN32
        if(external_){legacy_.reset_session();return;}
#endif
        if(device_epoch)native_.reset(device_epoch);else native_.soft_reset();
    }
    bool connected()const{
#ifndef _WIN32
        if(external_)return legacy_.connected();
#endif
        return native_.connected();
    }
    unsigned pending()const{
#ifndef _WIN32
        if(external_)return unsigned(legacy_.pending());
#endif
        return native_.pending();
    }
    void poll(){
#ifndef _WIN32
        if(external_){legacy_.poll();return;}
#endif
        // The native supervisor polls independently; no eager child startup.
    }
    std::ptrdiff_t send_batch(const uint8_t* data,std::size_t length,uint64_t accepted){
#ifndef _WIN32
        if(external_)return legacy_.send_batch(data,length);
#endif
        return native_.access([&](LinkDriver& d){return d.client.send_batch(data,length,accepted);},std::ptrdiff_t(0));
    }
    bool pump_batch(MidiBatch& batch,unsigned budget=8) {
#ifndef _WIN32
        if(external_){
            for(unsigned i=0;i<budget;++i){
                const uint8_t* bytes=nullptr;unsigned size=0;if(!batch.front(bytes,size))break;
                const auto n=legacy_.send_batch(bytes,size);
                if(n<0){batch.connection(false);return false;}
                if(!n)break;
                batch.sent(unsigned(n));
            }
            return true;
        }
#endif
        return native_.access([&](LinkDriver& d){return pump_native_batch(batch,d.client,[](const WrittenBatch&){},budget).ok;},true);
    }
    bool enqueue(const Request& request,uint16_t& error){
#ifndef _WIN32
        if(external_)return legacy_.enqueue(request,error);
#endif
        error=full_result;return native_.access([&](LinkDriver& d){return d.client.enqueue(request,error,request.accepted_us);},false);
    }
    bool completion(Completion& out){
#ifndef _WIN32
        if(external_){MidiCompletion legacy;if(!legacy_.completion(legacy))return false;out.ticket=legacy.ticket;out.result=legacy.result;return true;}
#endif
        return native_.access([&](LinkDriver& d){return d.client.completion(out);},false);
    }
};
}}
#endif
