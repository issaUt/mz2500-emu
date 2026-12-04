#ifndef MZ2500_READONLY_FILE_HOST_CHANNEL_H
#define MZ2500_READONLY_FILE_HOST_CHANNEL_H
#include "process_channel.h"
#include "link_driver.h"
#include "../link_supervisor.h"
#ifndef _WIN32
#include "unix_channel.h"
#endif
namespace mzpico { namespace file {
class HostChannel {
    control::LinkSupervisor<LinkDriver> process_;
#ifndef _WIN32
    UnixChannel socket_;
#endif
    bool socket_selected_=false,requested_=false;
public:
    std::vector<uint8_t> manage(const std::vector<uint8_t>& request){if(socket_selected_)return control::response(request,control::Unsupported);return process_.manage(request);}
    bool snapshot(control::LinkSnapshot& out)const{return process_.snapshot(out);}
    control::Code lifecycle(uint16_t operation){return socket_selected_?control::Unsupported:process_.lifecycle(operation);}
    void remember(const control::LinkSettings& settings){process_.remember(settings);}
    void epoch(uint32_t value){process_.epoch(value);}
    void reset_management(uint32_t epoch){if(!socket_selected_)process_.reset(epoch);}
    void configure(const char* path){
#ifndef _WIN32
        if(path && *path){socket_.configure(path);socket_selected_=requested_=true;}
#else
        (void)path;
#endif
    }
    bool start(const std::vector<std::string>& args){
        if(socket_selected_)return true;
        requested_=true;return process_.prepare([&](LinkDriver& d){d.configure(args);},0);
    }
    bool external()const{return socket_selected_;}
    bool enabled()const{return requested_;}
    void close(){
#ifndef _WIN32
        if(socket_selected_){socket_.close();return;}
#endif
        process_.soft_reset();
    }
    int connect(){
#ifndef _WIN32
        if(socket_selected_)return socket_.connect();
#endif
        const auto code=process_.lifecycle(control::EnsureStarted);
        return code==control::Ok?(process_.connected()?1:0):(code==control::Pending?0:-1);
    }
    std::ptrdiff_t write(const uint8_t* data,std::size_t size){
#ifndef _WIN32
        if(socket_selected_)return socket_.write(data,size);
#endif
        return process_.access([&](LinkDriver& d){return d.write(data,size);},std::ptrdiff_t(0));
    }
    std::ptrdiff_t read(uint8_t* data,std::size_t size){
#ifndef _WIN32
        if(socket_selected_)return socket_.read(data,size);
#endif
        return process_.access([&](LinkDriver& d){return d.read(data,size);},std::ptrdiff_t(0));
    }
};
}}
#endif
