#ifndef MZ2500_MIDI_HOST_PROCESS_CLIENT_H
#define MZ2500_MIDI_HOST_PROCESS_CLIENT_H
#include "protocol.h"
#include "../diagnostic_log.h"
#include "../device_control.h"
#include "../link_status.h"
#ifndef MIDI_CORE_HEADER
#define MIDI_CORE_HEADER "../pico_core.h"
#endif
#ifndef MIDI_PROCESS_HEADER
#define MIDI_PROCESS_HEADER "../file/process_channel.h"
#endif
#include MIDI_CORE_HEADER
#include MIDI_PROCESS_HEADER
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <thread>

namespace mzpico { namespace midi_host {
constexpr uint16_t written_result=0x0100,disconnected_result=0x8101,full_result=0x8102,
    bad_message_result=0x8103,bad_operation_result=0x8104,transport_result=0x8105;
struct Completion {Ticket ticket;uint16_t result=0;};
enum class HandoffResult {Accepted,Full,Disconnected,BadMessage};
struct WrittenBatch {uint32_t generation=0,sequence=0;unsigned framed_size=0;uint64_t accepted_us=0;};
inline bool complete_on_owner(Bus& bus,const Completion& completion){
    auto* owner=bus.device(completion.ticket.device);
    return owner && owner->complete(completion.ticket,completion.result,{});
}
inline uint64_t monotonic_us(){return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());}

struct ClientState {
    struct Packet {
        Frame frame;Ticket ticket;
        bool used=false,legacy=false,written=false,reported=false,done=false,queued_batch=false;
    };
    std::mutex mutex;
    std::array<Packet,staging_capacity_limit> packets;
    std::atomic<uint32_t> wanted{1},ready{0};
    std::atomic<uint32_t> reset_epoch{0};
    std::atomic<unsigned> legacy_pending{0};
    std::atomic<unsigned> reserved_count{0};
    std::atomic<bool> stopping{false},healthy{true},alive{true};
    uint64_t session;
    uint32_t next_sequence=1;
    unsigned capacity=0;
    std::atomic<bool> control_supported{false};
    std::atomic<uint32_t> failure_stage{0},failure_error{0},exit_value{0},diagnostic_flags{0};
    std::vector<uint8_t> control_input,control_output;
    bool control_sent=false,control_done=false;uint32_t control_serial=0;unsigned control_total=0;
    Profile profile;unsigned delay_ms;const unsigned startup_delay_ms,requested_capacity;
    file::ProcessSlot process;
    ClientState(uint64_t id,Profile p,unsigned delay,unsigned requested=staging_capacity_limit,unsigned startup=UINT32_MAX)
        :session(id),profile(p),delay_ms(delay),startup_delay_ms(startup==UINT32_MAX?delay:startup),requested_capacity(requested){}
    bool connected()const{return healthy.load() && ready.load()==wanted.load() && ready.load()!=0;}
    void recount(){
        unsigned count=0,reserved=0;const auto generation=wanted.load();
        for(auto& p:packets){
            if(p.used && p.done && p.reported)p=Packet();
            if(p.used)++reserved;
            if(p.used && p.legacy && p.frame.generation==generation)++count;
        }
        legacy_pending.store(count);
        reserved_count.store(reserved);
    }
    void failed(const char* reason="unspecified"){
        uint32_t stage=control::ProtocolStage,error=0;
        if(std::strcmp(reason,"process.start")==0){stage=process.start_stage;error=process.start_error;}
        else if(std::strcmp(reason,"pipe.read")==0){stage=control::ReadStage;error=process.read_error;}
        else if(std::strcmp(reason,"pipe.write")==0){stage=control::WriteStage;error=process.write_error;}
        else if(std::strcmp(reason,"control.ready_timeout")==0)stage=control::HandshakeStage;
        else if(std::strcmp(reason,"thread.start")==0 || std::strcmp(reason,"worker.exception")==0)stage=control::ThreadStage;
        if(!failure_stage.load()){failure_error.store(error);failure_stage.store(stage);if(error)diagnostic_flags.fetch_or(control::NativeErrorValid);}
        if(healthy.exchange(false))diagnostic::log("midi-client","failed","reason=%s session=%llu wanted=%u ready=%u requested_capacity=%u reserved=%u",reason,static_cast<unsigned long long>(session),wanted.load(),ready.load(),requested_capacity,reserved_count.load());
        ready.store(0);
    }
    void retire(){
        bool forced=false;
        diagnostic::log("midi-client","retire_begin","session=%llu stopping=%u healthy=%u capacity=%u start_error=%u read_error=%u write_error=%u",static_cast<unsigned long long>(session),unsigned(stopping.load()),unsigned(healthy.load()),capacity,process.start_error,process.read_error,process.write_error);
        process.pipes_close();
        const auto start=monotonic_us();
        while(process.occupied() && monotonic_us()-start<3000000)std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if(process.occupied()){
            forced=true;
            diagnostic::log("midi-client","retire_timeout","session=%llu timeout_ms=3000",static_cast<unsigned long long>(session));
#ifdef _WIN32
            const bool terminated=TerminateProcess(process.process,3)!=FALSE;const DWORD error=terminated?0:GetLastError();
            diagnostic::log("midi-client","retire_force","session=%llu success=%u native_error=%lu",static_cast<unsigned long long>(session),unsigned(terminated),static_cast<unsigned long>(error));
            WaitForSingleObject(process.process,1000);process.occupied();
#else
            ::kill(process.process,SIGTERM);
            const auto until=monotonic_us()+1000000;
            while(process.occupied() && monotonic_us()<until)std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if(process.occupied()){
                const auto pid=process.process;::kill(pid,SIGKILL);
                int status=0;pid_t reaped;do{reaped=::waitpid(pid,&status,0);}while(reaped<0 && errno==EINTR);
                if(reaped==pid){process.exit_code=uint32_t(WIFEXITED(status)?WEXITSTATUS(status):128+WTERMSIG(status));process.exit_code_valid=true;}
                else process.wait_error=uint32_t(errno);
                process.process=-1;
            }
#endif
        }
        // A still-retiring owned process continues to occupy its slot.
        while(process.occupied())std::this_thread::sleep_for(std::chrono::milliseconds(50));
        diagnostic::log("midi-client","retire_end","session=%llu exit_valid=%u exit_code=%u wait_error=%u forced=%u",static_cast<unsigned long long>(session),unsigned(process.exit_code_valid),process.exit_code,process.wait_error,unsigned(forced));
        exit_value.store(process.exit_code);if(process.exit_code_valid)diagnostic_flags.fetch_or(control::ExitCodeValid);
        if(forced)diagnostic_flags.fetch_or(control::ForcedRetire);
        alive.store(false);
    }
    void run(const std::vector<std::string>& arguments){
        try {
            const bool base_log=diagnostic::arguments_enabled(arguments);bool restored_log=false;
            for(std::size_t i=0;i+1<arguments.size();++i)if(arguments[i]=="--managed-log")restored_log=arguments[i+1]=="on";
            diagnostic::configure("midi-client",base_log || restored_log);
            diagnostic::log("midi-client","start","session=%llu profile=%u delay_ms=%u requested_capacity=%u",static_cast<unsigned long long>(session),unsigned(profile),delay_ms,requested_capacity);
            if(!process.start(arguments)){failed("process.start");retire();return;}
            Decoder decoder;std::vector<uint8_t> outgoing;
            unsigned offset=0;int outgoing_slot=-1;uint32_t current_generation=0;
            bool bound=false,control_wait=false;
            uint64_t control_deadline=0;
            auto receive=[&](const Frame& f){
                auto reject=[&](const char* reason){diagnostic::log("midi-client","receive_rejected","reason=%s kind=%u session_match=%u frame_gen=%u current_gen=%u wanted=%u sequence=%u size=%u capacity=%u",reason,unsigned(f.kind),unsigned(f.session==session),f.generation,current_generation,wanted.load(),f.sequence,unsigned(f.size),capacity);return false;};
                if(f.session!=session)return reject("session");
                if(f.kind==Kind::ControlReply){
                    if(f.generation<wanted.load())return true;
                    std::lock_guard<std::mutex> lock(mutex);
                    if(!control_supported.load() || !control_sent || control_done || f.generation!=current_generation || f.sequence!=control_serial || f.size<3)return reject("management.fields");
                    const unsigned offset=f.data[0],total=f.data[1];if(total<32 || total>128 || offset!=control_output.size() || offset+f.size-2>total || (control_total && control_total!=total))return reject("management.chunk");
                    control_total=total;control_output.insert(control_output.end(),f.data.begin()+2,f.data.begin()+f.size);
                    if(control_output.size()==total){
                        if(!control::valid_reply(control_input,control_output))return reject("management.reply");control_done=true;
                        const auto operation=control::get(control_input,10,2);if(operation==control::LogSet || operation==control::LogGet)diagnostic::configure("midi-client",(control_output[15]&control::LogEnabled)!=0);
                        if(operation==control::ConfigSet && control::get(control_output,12,2)==control::Ok)delay_ms=control::get(control_output,24,4);
                    }
                    return true;
                }
                if(f.kind==Kind::Ready){
                    if(!control_wait || f.generation!=current_generation || f.sequence || f.size!=6 ||
                       !f.data[0] || f.data[0]>requested_capacity || f.data[1]!=message_limit ||
                       f.data[2]!=uint8_t(profile) || (f.data[3]&~1u) || get(f.data.data()+4,2)!=delay_ms)return reject("ready.fields");
                    if(capacity && f.data[0]!=capacity)return reject("ready.capacity.changed");
                    if(!capacity && f.data[0]>capacity_limit && f.vm_us!=staging_request(requested_capacity,true))return reject("ready.cookie");
                    std::lock_guard<std::mutex> lock(mutex);capacity=f.data[0];
                    bound=true;control_wait=false;
                    control_supported.store((f.data[3]&1)!=0);
                    if(wanted.load()==f.generation)ready.store(f.generation);
                    diagnostic::log("midi-client","ready","session=%llu generation=%u wanted=%u capacity=%u",static_cast<unsigned long long>(session),f.generation,wanted.load(),capacity);
                    return true;
                }
                if(f.kind!=Kind::Complete || f.size || !f.sequence)return reject("complete.fields");
                if(f.generation<wanted.load())return true; // Superseded local completion, never replay.
                if(f.generation!=current_generation)return reject("complete.generation");
                std::lock_guard<std::mutex> lock(mutex);
                for(auto& p:packets)if(p.used && p.frame.generation==f.generation && p.frame.sequence==f.sequence){
                    if(p.done || !p.written || p.frame.vm_us!=f.vm_us)return reject("complete.receipt");
                    p.done=true;recount();return true;
                }
                return reject("complete.unknown");
            };
            while(!stopping.load() && healthy.load()) {
                // Only this worker touches OS IPC. No pipe/WinMM wait occurs on the VM thread.
                uint8_t incoming[frame_limit];
                for(unsigned budget=0;budget<8;++budget){
                    const auto n=process.read(incoming,sizeof(incoming));
                    if(n<0){failed("pipe.read");break;}if(!n)break;
                    if(!decoder.feed(incoming,std::size_t(n),receive)){diagnostic::log("midi-client","decoder_failed","reason=%s buffered=%u",decoder.failure_reason(),decoder.buffered());failed("decoder.feed");break;}
                }
                if(!healthy.load())break;
                if(control_wait && monotonic_us()>=control_deadline){failed("control.ready_timeout");break;}
                // Drain already-owned copies without waiting for another VM tick.
                // The per-wake budget and following sleep keep work/idle CPU bounded.
                for(unsigned send_budget=0;send_budget<8 && healthy.load();++send_budget) {
                if(outgoing.empty()) {
                    const auto desired=wanted.load();
                    if(desired!=current_generation && !control_wait){
                        std::lock_guard<std::mutex> lock(mutex);
                        for(auto& p:packets)p=Packet();
                        if(!control_input.empty() && !control_done){control_output=control::response(control_input,control::Unknown);control_done=true;}
                        legacy_pending.store(0);reserved_count.store(0);ready.store(0);next_sequence=1;
                        current_generation=desired;
                        Frame control;control.kind=bound?Kind::Reset:Kind::Hello;
                        diagnostic::log("midi-client",bound?"reset_sent":"hello_sent","session=%llu generation=%u",static_cast<unsigned long long>(session),desired);
                        control.session=session;control.generation=desired;
                        if(!bound)control.vm_us=staging_request(requested_capacity,true);
                        else{control.vm_us=reset_epoch.exchange(0);if(control.vm_us){delay_ms=startup_delay_ms;diagnostic::configure("midi-client",base_log);}}
                        outgoing=encode(control);offset=0;outgoing_slot=-1;control_wait=false;
                    }else if(!control_wait && connected()) {
                        std::lock_guard<std::mutex> lock(mutex);
                        if(!control_input.empty() && !control_sent && !control_done){
                            Frame command;command.kind=Kind::Control;command.session=session;command.generation=current_generation;command.sequence=control_serial;command.size=uint8_t(control_input.size());std::copy(control_input.begin(),control_input.end(),command.data.begin());
                            outgoing=encode(command);offset=0;outgoing_slot=-2;
                        }
                        unsigned choice=staging_capacity_limit;uint32_t sequence=UINT32_MAX;
                        for(unsigned i=0;i<staging_capacity_limit;++i){
                            const auto& p=packets[i];
                            if(p.used && !p.written && p.frame.generation==desired && p.frame.sequence<sequence){choice=i;sequence=p.frame.sequence;}
                        }
                        if(outgoing.empty() && choice<staging_capacity_limit){outgoing=encode(packets[choice].frame);offset=0;outgoing_slot=int(choice);}
                    }
                }
                if(outgoing.empty())break;
                if(!outgoing.empty()) {
                    const auto n=process.write(outgoing.data()+offset,outgoing.size()-offset);
                    if(n<0){failed("pipe.write");break;}
                    if(!n)break;
                    offset+=unsigned(n);
                    if(offset==outgoing.size()){
                        if(outgoing_slot>=0){
                            std::lock_guard<std::mutex> lock(mutex);
                            auto& p=packets[unsigned(outgoing_slot)];
                            if(p.used && p.frame.generation==current_generation)p.written=true;
                        }else if(outgoing_slot==-2){std::lock_guard<std::mutex> lock(mutex);control_sent=true;}
                        else{control_wait=true;control_deadline=monotonic_us()+3000000;}
                        outgoing.clear();offset=0;outgoing_slot=-1;
                    }
                }
                }
                std::this_thread::sleep_for(std::chrono::microseconds(200));
            }
        }catch(...){failed("worker.exception");}
        ready.store(0);retire();
    }
};
struct ProcessRegistry {
    std::mutex mutex;std::array<std::weak_ptr<ClientState>,2> workers;
};
inline ProcessRegistry& registry(){static ProcessRegistry value;return value;}

class ProcessClient {
    std::shared_ptr<ClientState> state_;
    std::vector<std::string> arguments_;
    unsigned slot_=0;bool requested_=false,attempted_=false;
    Profile profile_=Profile::Din31250;unsigned delay_=0,startup_delay_=0,requested_capacity_=staging_capacity_limit;
    int batch_slot_=-1;uint32_t batch_generation_=0,batch_sequence_=0;unsigned batch_size_=0;
    void start_if_available(){
        if(!requested_ || attempted_)return;
        auto& r=registry();std::unique_lock<std::mutex> lock(r.mutex,std::try_to_lock);
        if(!lock.owns_lock())return;
        if(auto prior=r.workers[slot_].lock())if(prior->alive.load())return;
        static std::atomic<uint64_t> serial{1};
        const uint64_t session=(monotonic_us()<<16)^serial.fetch_add(1);
        auto state=std::make_shared<ClientState>(session?session:1,profile_,delay_,requested_capacity_,startup_delay_);
        attempted_=true;
        try{const auto args=arguments_;std::thread([state,args](){state->run(args);}).detach();}
        catch(...){state->failed("thread.start");state->alive.store(false);state_=state;return;}
        r.workers[slot_]=state;state_=state;
    }
    int reserve_locked(const uint8_t* bytes,unsigned size,uint64_t vm,bool legacy,const Ticket& ticket){
        unsigned used=0,index=staging_capacity_limit;
        for(unsigned i=0;i<staging_capacity_limit;++i){if(state_->packets[i].used)++used;else if(index==staging_capacity_limit)index=i;}
        if(!state_->next_sequence){state_->failed("sequence.exhausted");return -1;}
        if(used>=state_->capacity || index==staging_capacity_limit)return -1;
        auto& p=state_->packets[index];p=ClientState::Packet();p.used=true;p.legacy=legacy;p.ticket=ticket;
        p.frame.kind=Kind::Note;p.frame.session=state_->session;p.frame.generation=state_->wanted.load();
        p.frame.sequence=state_->next_sequence++;p.frame.vm_us=vm;p.frame.size=uint8_t(size);
        std::copy(bytes,bytes+size,p.frame.data.begin());state_->recount();return int(index);
    }
public:
    ProcessClient()=default;
    ProcessClient(const ProcessClient&)=delete;
    ProcessClient& operator=(const ProcessClient&)=delete;
    ~ProcessClient(){close();}
    bool open(unsigned slot,const std::vector<std::string>& args,Profile profile=Profile::Din31250,unsigned delay=0,
              unsigned requested_capacity=staging_capacity_limit,unsigned startup_delay=UINT32_MAX){
        if(requested_ || slot>1 || args.empty() || delay>500 ||
           (requested_capacity!=capacity_limit && requested_capacity!=staging_capacity_limit))return false;
        slot_=slot;arguments_=args;profile_=profile;delay_=delay;startup_delay_=startup_delay==UINT32_MAX?delay:startup_delay;requested_capacity_=requested_capacity;
        attempted_=false;requested_=true;start_if_available();return true;
    }
    void close(){if(state_)state_->stopping.store(true);state_.reset();requested_=false;batch_slot_=-1;}
    void request_stop(){if(state_)state_->stopping.store(true);else requested_=false;}
    void link_diagnostics(control::LinkSnapshot& out)const{
        if(!state_)return;
        const auto stage=state_->failure_stage.load();if(stage)out.stage=stage;
        out.error=state_->failure_error.load();out.exit_code=state_->exit_value.load();out.details|=state_->diagnostic_flags.load();
    }
    void reset_session(uint32_t device_epoch=0){
        batch_slot_=-1;
        if(!state_)return;
        if(device_epoch)state_->reset_epoch.store(device_epoch);
        const auto gen=state_->wanted.load();
        if(gen==UINT32_MAX){state_->failed("generation.exhausted");state_->stopping.store(true);return;}
        state_->wanted.store(gen+1);state_->ready.store(0);
    }
    bool connected()const{return state_ && state_->connected();}
    bool transport_failed()const{return state_ && !state_->healthy.load();}
    unsigned negotiated_capacity()const{return connected()?state_->capacity:0;}
    unsigned pending()const{return state_?state_->legacy_pending.load():0;}
    void poll(){start_if_available();}
    bool enqueue(const Request& request,uint16_t& error,uint64_t accepted_vm_us){
        if(request.operation!=1){error=bad_operation_result;return false;}
        if(!valid_message(request.payload.data(),request.payload.size())){error=bad_message_result;return false;}
        if(!connected()){error=disconnected_result;return false;}
        std::unique_lock<std::mutex> lock(state_->mutex,std::try_to_lock);
        if(!lock.owns_lock()){error=full_result;return false;}
        if(state_->legacy_pending.load()>=8 || reserve_locked(request.payload.data(),unsigned(request.payload.size()),accepted_vm_us,true,request.ticket)<0){error=full_result;return false;}
        error=0;return true;
    }
    bool completion(Completion& result){
        if(!state_)return false;
        std::unique_lock<std::mutex> lock(state_->mutex,std::try_to_lock);if(!lock.owns_lock())return false;
        const auto generation=state_->wanted.load();
        ClientState::Packet* selected=nullptr;
        for(auto& p:state_->packets)if(p.used && p.legacy && !p.reported && p.frame.generation==generation &&
            (p.written || !state_->healthy.load()) && (!selected || p.frame.sequence<selected->frame.sequence))selected=&p;
        if(selected){
            auto& p=*selected;result.ticket=p.ticket;result.result=p.written?written_result:transport_result;p.reported=true;
            if(!state_->healthy.load())p.done=true;
            state_->recount();return true;
        }
        return false;
    }
    std::ptrdiff_t send_batch(const uint8_t* bytes,std::size_t length,uint64_t accepted_vm_us){
        if(!connected())return -1;
        if(length<2 || length>message_limit+2 || get(bytes,2)!=length-2 || !valid_message(bytes+2,length-2))return -1;
        std::unique_lock<std::mutex> lock(state_->mutex,std::try_to_lock);if(!lock.owns_lock())return 0;
        const auto generation=state_->wanted.load();
        if(batch_slot_>=0){
            auto& p=state_->packets[unsigned(batch_slot_)];
            if(!p.used || p.frame.generation!=batch_generation_ || p.frame.sequence!=batch_sequence_ || batch_generation_!=generation)return -1;
            if(length!=batch_size_ || p.frame.size!=length-2 || !std::equal(bytes+2,bytes+length,p.frame.data.begin()) || accepted_vm_us!=p.frame.vm_us)return -1;
            if(!p.written)return 0;
            p.reported=true;batch_slot_=-1;state_->recount();return std::ptrdiff_t(length);
        }
        const int index=reserve_locked(bytes+2,unsigned(length-2),accepted_vm_us,false,Ticket());
        if(index<0)return 0;
        batch_slot_=index;batch_generation_=generation;batch_sequence_=state_->packets[unsigned(index)].frame.sequence;batch_size_=unsigned(length);
        return 0;
    }
    HandoffResult handoff_batch(const uint8_t* bytes,std::size_t length,uint64_t accepted_vm_us) {
        if(length<2 || length>message_limit+2 || get(bytes,2)!=length-2 || !valid_message(bytes+2,length-2))return HandoffResult::BadMessage;
        if(!connected())return HandoffResult::Disconnected;
        std::unique_lock<std::mutex> lock(state_->mutex,std::try_to_lock);
        if(!lock.owns_lock() || batch_slot_>=0)return HandoffResult::Full;
        const int index=reserve_locked(bytes+2,unsigned(length-2),accepted_vm_us,false,Ticket());
        if(index<0)return HandoffResult::Full;
        state_->packets[unsigned(index)].queued_batch=true;
        return HandoffResult::Accepted;
    }
    bool batch_written(WrittenBatch& result) {
        if(!state_)return false;
        std::unique_lock<std::mutex> lock(state_->mutex,std::try_to_lock);
        if(!lock.owns_lock())return false;
        const auto generation=state_->wanted.load();
        ClientState::Packet* selected=nullptr;
        for(auto& packet:state_->packets)
            if(packet.used && packet.queued_batch && !packet.reported && packet.frame.generation==generation &&
               (!selected || packet.frame.sequence<selected->frame.sequence))selected=&packet;
        if(!selected || !selected->written)return false;
        result.generation=selected->frame.generation;result.sequence=selected->frame.sequence;
        result.framed_size=unsigned(selected->frame.size)+2;result.accepted_us=selected->frame.vm_us;
        selected->reported=true;state_->recount();return true;
    }
    unsigned reserved()const{
        return state_?state_->reserved_count.load():0;
    }
    std::vector<uint8_t> manage(const std::vector<uint8_t>& request){
        control::Request decoded;if(!control::decode(request,decoded))return control::response(request,control::BadRequest);
        if(!state_ || !state_->healthy.load())return control::response(request,control::BackendDown);
        if(!connected())return control::response(request,control::Pending);
        if(!state_->control_supported.load())return control::response(request,control::Unsupported);
        std::unique_lock<std::mutex> lock(state_->mutex,std::try_to_lock);if(!lock.owns_lock())return control::response(request,control::Pending);
        if(state_->control_input==request){
            if(!state_->control_done)return control::response(request,control::Pending);
            const auto out=state_->control_output;if(decoded.read_only())state_->control_input.clear();return out;
        }
        if(!state_->control_input.empty() && !state_->control_done)return control::response(request,control::Busy);
        if(decoded.operation==control::ConfigSet && state_->reserved_count.load())return control::response(request,control::Busy);
        if(state_->control_serial==UINT32_MAX)return control::response(request,control::Exhausted);
        ++state_->control_serial;state_->control_input=request;state_->control_output.clear();state_->control_total=0;state_->control_sent=state_->control_done=false;
        return control::response(request,control::Pending);
    }
    bool worker_finished()const{return !requested_ || (attempted_ && state_ && !state_->alive.load());}
};
struct BatchPumpProgress {unsigned handed=0,written=0;bool blocked=false,ok=true;};
template<class Observer> inline BatchPumpProgress pump_native_batch(MidiBatch& core,ProcessClient& client,Observer observed,unsigned budget=8) {
    BatchPumpProgress progress;
    if(!client.connected()){core.connection(false);return progress;}
    for(unsigned i=0;i<budget;++i) {
        WrittenBatch receipt;if(!client.batch_written(receipt))break;
        if(!core.written_handoff(receipt.framed_size,receipt.accepted_us)){
            diagnostic::log("midi-client","owner_receipt_rejected","generation=%u sequence=%u size=%u core_generation=%u core_pending=%u",receipt.generation,receipt.sequence,receipt.framed_size,core.generation(),core.pending());
            core.connection(false);progress.ok=false;return progress;
        }
        ++progress.written;observed(receipt);
    }
    for(unsigned i=0;i<budget;++i) {
        const uint8_t* bytes=nullptr;unsigned size=0;uint64_t accepted=0;
        if(!core.handoff_front(bytes,size,accepted))break;
        const auto result=client.handoff_batch(bytes,size,accepted);
        if(result==HandoffResult::Full){progress.blocked=true;break;}
        if(result!=HandoffResult::Accepted || !core.handed_off()){
            core.connection(false);progress.ok=false;return progress;
        }
        ++progress.handed;
    }
    return progress;
}
}}
#endif
