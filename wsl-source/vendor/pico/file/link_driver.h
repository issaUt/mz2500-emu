#include "stream_protocol.h"
#ifndef MZ2500_FILE_LINK_DRIVER_H
#define MZ2500_FILE_LINK_DRIVER_H
#include "process_channel.h"
#include <memory>
namespace mzpico { namespace file {
// All ProcessChannel and ProcessSlot calls are made by LinkSupervisor's worker.
class LinkDriver {
    std::vector<std::string> args_;std::unique_ptr<ProcessChannel> channel_;
    bool stopped_=true,stopping_=false,failed_=false,ready_=false,waiting_=false,forced_=false;
    control::Bytes tx_,rx_;uint32_t epoch_=0;
public:
    void configure(const std::vector<std::string>& args){args_=args;}
    bool start(const control::LinkSettings& settings,uint32_t epoch){
        if(!finished())return false;clear();auto args=args_;
        args.insert(args.end(),{"--managed-log",settings.log?"on":"off"});
        channel_.reset(new ProcessChannel());stopped_=false;stopping_=failed_=forced_=false;
        if(!channel_->start(args)){failed_=true;return false;}
        epoch_=epoch;if(epoch_)channel_->reset_management(epoch_);return true;
    }
    void stop(){
        if(stopped_)return;stopping_=true;ready_=false;
        process_slot().pipes_close();tx_.clear();rx_.clear();waiting_=false;
    }
    void force_stop(){
        if(forced_ || !process_slot().occupied())return;forced_=true;
#ifdef _WIN32
        if(!TerminateProcess(process_slot().process,3))process_slot().wait_error=GetLastError();
#else
        if(::kill(process_slot().process,SIGKILL))process_slot().wait_error=uint32_t(errno);
#endif
    }
    bool running()const{return !stopped_;}
    bool finished()const{return stopped_;}
    void clear(){channel_.reset();stopped_=true;ready_=false;stopping_=false;waiting_=false;tx_.clear();rx_.clear();}
    bool failed()const{return failed_;}
    bool connected()const{return ready_ && !stopping_ && !failed_;}
    bool busy()const{return waiting_ || !tx_.empty() || !rx_.empty();}
    unsigned pending()const{return 0;}
    void poll(){
        if(stopped_)return;
        if(stopping_){if(!process_slot().occupied()){stopped_=true;stopping_=false;}return;}
        if(failed_){stop();return;}
        if(!process_slot().occupied()){failed_=true;ready_=false;stopped_=true;return;}
        const int connection=channel_->connect();
        if(connection<0){failed_=true;stop();return;}
        ready_=connection==1;if(!ready_)return;
        if(!tx_.empty()){
            const auto n=channel_->write(tx_.data(),tx_.size());
            if(n<0){failed_=true;stop();return;}
            if(n){tx_.clear();waiting_=true;}
        }
        if(waiting_){
            uint8_t bytes[528];const auto n=channel_->read(bytes,sizeof(bytes));
            if(n<0){failed_=true;stop();return;}
            if(n){rx_.assign(bytes,bytes+n);waiting_=false;}
        }
    }
    void hard_reset(uint32_t epoch){epoch_=epoch;if(channel_){soft_reset();channel_->reset_management(epoch);}}
    void soft_reset(){if(channel_)channel_->close();ready_=false;waiting_=false;tx_.clear();rx_.clear();}
    control::Bytes manage(const control::Bytes& request){return channel_?channel_->manage(request):control::response(request,control::BackendDown);}
    std::ptrdiff_t write(const uint8_t* bytes,std::size_t size){
        if(!connected())return -1;if(size>stream::write_frame_bytes+2)return -1;if(busy())return 0;
        tx_.assign(bytes,bytes+size);return std::ptrdiff_t(size);
    }
    std::ptrdiff_t read(uint8_t* bytes,std::size_t size){
        if(!connected())return -1;if(rx_.empty())return 0;if(size<rx_.size())return -1;
        const auto n=rx_.size();std::copy(rx_.begin(),rx_.end(),bytes);rx_.clear();return std::ptrdiff_t(n);
    }
    void diagnostics(control::LinkSnapshot& out)const{
        const auto& p=process_slot();
        if(p.start_error){out.stage=p.start_stage;out.error=p.start_error;}
        else if(p.read_error){out.stage=control::ReadStage;out.error=p.read_error;}
        else if(p.write_error){out.stage=control::WriteStage;out.error=p.write_error;}
        else if(p.wait_error){out.stage=control::RetireStage;out.error=p.wait_error;}
        else if(failed_ && !out.stage)out.stage=control::HandshakeStage;
        if(out.error)out.details|=control::NativeErrorValid;
        if(p.exit_code_valid){out.exit_code=p.exit_code;out.details|=control::ExitCodeValid;}
        if(forced_)out.details|=control::ForcedRetire;
    }
};
}}
#endif
