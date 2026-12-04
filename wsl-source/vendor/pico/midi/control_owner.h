#ifndef MZ2500_MIDI_CONTROL_OWNER_H
#define MZ2500_MIDI_CONTROL_OWNER_H
#include "../pico_core.h"
namespace mzpico { namespace midi_host {
class ControlOwner {
    control::Cache cache_;bool barrier_=false,reset_wait_=false;control::Bytes request_,reply_;
    template<class Transport> control::Bytes execute(Core& core,Transport& midi,uint32_t& tracked,const control::Bytes& bytes){
        control::Request decoded;control::decode(bytes,decoded);auto* batch=core.midi_batch();
        if(decoded.operation!=control::ConfigSet){
            auto reply=midi.manage(bytes);
            if(control::get(reply,12,2)==control::Ok){
                if(decoded.operation==control::ConfigGet && batch)control::put(reply,28,batch->generation(),4);
                if(decoded.operation==control::Status)control::put(reply,20,(std::max)(cache_.highwater(),control::get(reply,20,4)),4);
            }
            return reply;
        }
        if(request_==bytes && !reply_.empty()){
            if(reset_wait_){
                if(midi.failed()){reply_=control::response(bytes,control::BackendDown);reset_wait_=barrier_=false;return reply_;}
                if(!midi.connected())return control::response(bytes,control::Pending);
                reset_wait_=barrier_=false;if(batch){batch->connection(true);control::put(reply_,28,batch->generation(),4);}
            }
            return reply_;
        }
        if(barrier_ && request_!=bytes)return control::response(bytes,control::Busy);
        if(!barrier_){
            if((batch && batch->pending()) || midi.reserved() || core.job_count(0x4d49))return control::response(bytes,control::Busy);
            request_=bytes;reply_.clear();barrier_=true;
        }
        auto reply=midi.manage(bytes);const auto result=control::get(reply,12,2);
        if(result==control::Pending)return reply;
        reply_=reply;if(result!=control::Ok){barrier_=false;return reply;}
        if(batch){batch->connection(false);tracked=batch->generation();}
        midi.reset_session();reset_wait_=true;return control::response(bytes,control::Pending);
    }
public:
    bool blocked()const{return barrier_;}
    void reset(){barrier_=reset_wait_=false;request_.clear();reply_.clear();cache_.reset(0);}
    template<class Transport> control::Bytes manage(Core& core,Transport& midi,uint32_t& tracked,const control::Bytes& bytes){
        return cache_.transact(bytes,[&](const control::Request&,const control::Bytes& request){return execute(core,midi,tracked,request);});
    }
};
}}
#endif
