#ifndef MZ2500_PICO_LINK_SUPERVISOR_H
#define MZ2500_PICO_LINK_SUPERVISOR_H
#include "link_status.h"
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <thread>
namespace mzpico { namespace control {
// The shared state outlives the VM object. Only this worker starts/reaps children.
// VM-facing calls take a try-lock and copy bounded data; they never touch IPC.
template<class Driver> class LinkSupervisor {
    struct Shared {
        std::mutex mutex;Driver driver;LinkSnapshot status;
        std::atomic<uint32_t> settings{100u<<12};Bytes input,output;bool done=false;
        std::atomic<unsigned> command{0},reset{0};std::atomic<bool> shutdown{false};
        std::atomic<uint32_t> epoch{0};
        std::atomic<bool> worker_failed{false},busy{false};
        std::atomic<bool> published_ready{false};std::atomic<unsigned> pending{0};
        std::atomic<bool> reset_soft{false};bool configured=false;
    };
    std::shared_ptr<Shared> state_=std::make_shared<Shared>();bool launched_=false;
    static uint64_t now(){return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());}
    static void run(const std::shared_ptr<Shared>& s){
        bool stopping=false,restarting=false,timed_out=false;uint64_t deadline=0;
        for(;;){
            {
                std::lock_guard<std::mutex> lock(s->mutex);
                auto& status=s->status;auto& driver=s->driver;
                unsigned command=s->command.exchange(0);
                if(s->shutdown.load() && !stopping){command=2;restarting=false;}
                if(command==1 || command==3){
                    timed_out=false;
                    if(command==3 && driver.running()){
                        driver.stop();stopping=true;restarting=true;status.state=Retiring;deadline=now()+10000;
                    }else{
                        ++status.attempt;++status.generation;status.state=Starting;status.stage=0;status.error=0;
                        status.details&=PreviousOutcomeUnknown;status.exit_code=0;deadline=now()+10000;
                        const auto packed=s->settings.load();LinkSettings settings;settings.port=uint16_t(packed&4095);settings.delay=uint16_t((packed>>12)&511);settings.log=(packed&(1u<<21))!=0;
                        if(!driver.start(settings,s->epoch.load())){status.state=Failed;status.stage=SpawnStage;driver.diagnostics(status);}
                    }
                    s->input.clear();s->output.clear();s->done=false;
                }else if(command==2){
                    timed_out=false;
                    driver.stop();stopping=true;restarting=false;status.state=Retiring;deadline=now()+10000;
                    s->input.clear();s->output.clear();s->done=false;
                }
                if(auto epoch=s->reset.exchange(0)){driver.hard_reset(epoch);s->input.clear();s->output.clear();s->done=false;}
                if(s->reset_soft.exchange(false))driver.soft_reset();
                driver.poll();
                s->busy.store(driver.busy());
                s->pending.store(driver.pending());
                if(status.state==Failed)driver.diagnostics(status);
                if(stopping){
                    if(driver.finished()){
                        driver.diagnostics(status);driver.clear();stopping=false;status.state=timed_out?Failed:Stopped;
                        if(restarting && !timed_out && !s->shutdown.load()){s->command.store(1);restarting=false;}
                    }else if(now()>=deadline){timed_out=true;restarting=false;status.stage=TimeoutStage;status.details|=PreviousOutcomeUnknown;driver.force_stop();}
                }else if(status.state==Starting || status.state==Ready){
                    if(driver.failed()){
                        status.state=Failed;status.details|=PreviousOutcomeUnknown;driver.diagnostics(status);
                    }else if(driver.connected()){
                        status.state=Ready;status.details|=SettingsRestored;
                    }else if(status.state==Starting && now()>=deadline){
                        status.state=Failed;status.stage=TimeoutStage;driver.stop();
                    }
                }
                if(status.state==Ready && !s->input.empty() && !s->done){
                    auto reply=driver.manage(s->input);
                    if(!valid_reply(s->input,reply)){s->output=response(s->input,IoError);s->done=true;}
                    else if(get(reply,12,2)!=Pending){s->output=std::move(reply);s->done=true;}
                }
                s->published_ready.store(status.state==Ready && driver.connected());
                if(s->shutdown.load() && driver.finished())break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    bool launch(){
        if(launched_)return !state_->worker_failed.load();
        try{auto s=state_;std::thread([s](){try{run(s);}catch(...){std::lock_guard<std::mutex> l(s->mutex);s->driver.stop();s->status.state=Failed;s->status.stage=ThreadStage;s->worker_failed.store(true);}}).detach();launched_=true;return true;}
        catch(...){state_->status.state=Failed;state_->status.stage=ThreadStage;state_->worker_failed.store(true);return false;}
    }
public:
    ~LinkSupervisor(){state_->shutdown.store(true);}
    template<class Configure> bool prepare(Configure configure,unsigned delay){
        if(state_->configured)return false;configure(state_->driver);state_->settings.store(delay<<12);state_->configured=true;return true;
    }
    bool snapshot(LinkSnapshot& out)const{
        std::unique_lock<std::mutex> l(state_->mutex,std::try_to_lock);if(!l.owns_lock())return false;
        out=state_->status;return true;
    }
    Code lifecycle(uint16_t operation){
        std::unique_lock<std::mutex> l(state_->mutex,std::try_to_lock);if(!l.owns_lock())return Pending;
        auto& s=*state_;if(!s.configured)return Unsupported;
        if(operation==Stop){
            if(s.status.state==NotStarted || s.status.state==Stopped)return Ok;
            if(s.status.state==Retiring)return s.status.stage==TimeoutStage?Unknown:Pending;
            if((s.driver.busy() || (!s.input.empty() && !s.done)) && s.status.state==Ready)return Busy;
            s.status.state=Retiring;s.published_ready.store(false);s.command.store(2);return launch()?Pending:IoError;
        }
        if(s.status.state==Retiring)return Busy;
        if(s.status.state==Starting)return Pending;
        if(s.status.state==Ready && operation==EnsureStarted)return Ok;
        if(operation==EnsureStarted && s.status.state==Failed)return BackendDown;
        if((s.driver.busy() || (!s.input.empty() && !s.done)) && s.status.state==Ready)return Busy;
        if(s.status.attempt==UINT32_MAX || s.status.generation==UINT32_MAX)return Exhausted;
        s.status.state=Starting;s.published_ready.store(false);s.command.store(operation==Reconnect?3:1);return launch()?Pending:IoError;
    }
    bool connected()const{
        return !state_->worker_failed.load() && !state_->reset.load() && !state_->reset_soft.load() && state_->published_ready.load();
    }
    bool failed()const{LinkSnapshot s;return snapshot(s) && (s.state==Failed || s.state==Stopped);}
    bool busy()const{return state_->busy.load();}
    unsigned pending()const{return state_->pending.load();}
    template<class F,class Result> Result inspect(F f,Result fallback)const{
        std::unique_lock<std::mutex> l(state_->mutex,std::try_to_lock);if(!l.owns_lock())return fallback;
        auto result=f(state_->driver);state_->busy.store(state_->driver.busy());state_->pending.store(state_->driver.pending());return result;
    }
    template<class F,class Result> Result access(F f,Result fallback){
        std::unique_lock<std::mutex> l(state_->mutex,std::try_to_lock);if(!l.owns_lock())return fallback;
        auto result=f(state_->driver);state_->busy.store(state_->driver.busy());state_->pending.store(state_->driver.pending());return result;
    }
    void remember(const LinkSettings& settings){
        state_->settings.store(uint32_t(settings.port)|(uint32_t(settings.delay)<<12)|(settings.log?(1u<<21):0));
    }
    void epoch(uint32_t value){state_->epoch.store(value);}
    void reset(uint32_t epoch){state_->epoch.store(epoch);state_->reset.store(epoch?epoch:1);}
    void soft_reset(){state_->reset_soft.store(true);}
    Bytes manage(const Bytes& request){
        std::unique_lock<std::mutex> l(state_->mutex,std::try_to_lock);if(!l.owns_lock())return response(request,Pending);
        if(state_->status.state!=Ready)return response(request,BackendDown);
        if(state_->input==request){
            if(!state_->done)return response(request,Pending);
            auto out=state_->output;Request r;decode(request,r);if(r.read_only())state_->input.clear();return out;
        }
        if(!state_->input.empty() && !state_->done)return response(request,Busy);
        state_->input=request;state_->output.clear();state_->done=false;return response(request,Pending);
    }
};
}}
#endif
