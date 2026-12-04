#ifndef MZ2500_MIDI_LINK_DRIVER_H
#define MZ2500_MIDI_LINK_DRIVER_H
#include "process_client.h"
#include "../link_status.h"
namespace mzpico { namespace midi_host {
class LinkDriver {
    std::vector<std::string> args_;unsigned slot_=1,delay_=100;Profile profile_=Profile::Din31250;
public:
    ProcessClient client;
    void configure(unsigned slot,const std::vector<std::string>& args,Profile profile,unsigned delay){slot_=slot;args_=args;profile_=profile;delay_=delay;}
    bool start(const control::LinkSettings& settings,uint32_t){
        if(!client.worker_finished())return false;client.close();
        auto args=args_;args.insert(args.end(),{"--managed-port",std::to_string(settings.port),"--managed-delay",std::to_string(settings.delay),"--managed-log",settings.log?"on":"off"});
        return client.open(slot_,args,profile_,settings.delay,staging_capacity_limit,delay_);
    }
    void stop(){client.request_stop();}
    void force_stop(){} // The native worker owns its bounded escalation/reaping.
    bool running()const{return !client.worker_finished();}
    bool finished()const{return client.worker_finished();}
    void clear(){client.close();}
    bool failed()const{return client.transport_failed();}
    bool connected()const{return client.connected();}
    bool busy()const{return client.reserved()!=0 || client.pending()!=0;}
    unsigned pending()const{return client.pending();}
    void poll(){client.poll();}
    void hard_reset(uint32_t epoch){client.reset_session(epoch);}
    void soft_reset(){client.reset_session();}
    control::Bytes manage(const control::Bytes& request){return client.manage(request);}
    void diagnostics(control::LinkSnapshot& status)const{client.link_diagnostics(status);}
};
}}
#endif
