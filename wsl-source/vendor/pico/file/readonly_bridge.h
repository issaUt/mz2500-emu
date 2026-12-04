#ifndef MZ2500_READONLY_FILE_BRIDGE_H
#define MZ2500_READONLY_FILE_BRIDGE_H
#include "../pico_core.h"
#include "readonly_constants.h"
#include "stream_protocol.h"
#include <cstring>

namespace mzpico { namespace file {
// Channel is host-specific; read/write return 0 for would-block, -1 for EOF/error.
// No filesystem call, blocking wait, or Core call from a worker is permitted here.
template<class Channel> class ReadonlyBridge {
    Channel& channel_;
    uint32_t epoch_ = 0;
    bool active_ = false;
    Request request_;
    std::vector<uint8_t> tx_,rx_;
    std::size_t sent_ = 0;
    void fail(Core& core) {
        if(active_) core.complete(request_.ticket,0x7e01,{});
        reset();
    }
public:
    explicit ReadonlyBridge(Channel& channel) : channel_(channel) {}
    ~ReadonlyBridge() { reset(); }
    bool busy() const { return active_; }
    void reset() { channel_.close();active_=false;tx_.clear();rx_.clear();sent_=0; }
    void poll(Core& core) {
        if(!channel_.enabled()) return;
        if(epoch_!=core.epoch()) { reset();epoch_=core.epoch(); }
        // Timeout/fetch/ACK can retire the job before the helper replies.
        if(active_ && !core.running(request_.ticket)) reset();
        if(!active_) {
            if(!core.take_pending(service,request_)) return;
            active_=true;
            if(request_.payload.size()<8 || request_.payload.size()>(request_.operation==stream::write_block?stream::write_payload_bytes:payload_limit)) { fail(core);return; }
            Header h;h.epoch=request_.ticket.epoch;h.request_id=request_.ticket.request_id;
            h.service=service;h.operation=request_.operation;
            auto bytes=encode(h,request_.payload);
            tx_={uint8_t(bytes.size()),uint8_t(bytes.size()>>8)};
            tx_.insert(tx_.end(),bytes.begin(),bytes.end());sent_=0;rx_.clear();
        }
        const int connected=channel_.connect();
        if(connected<0) { fail(core);return; }
        if(!connected) return;
        if(sent_<tx_.size()) {
            const auto n=channel_.write(tx_.data()+sent_,tx_.size()-sent_);
            if(n<0) { fail(core);return; }
            if(std::size_t(n)>tx_.size()-sent_) { fail(core);return; }
            sent_+=std::size_t(n);
            if(sent_<tx_.size()) return;
        }
        uint8_t buffer[stream::max_reply_bytes+2];
        const auto n=channel_.read(buffer,sizeof(buffer));
        if(n<0) { fail(core);return; }
        if(!n) return;
        if(std::size_t(n)>sizeof(buffer)) { fail(core);return; }
        rx_.insert(rx_.end(),buffer,buffer+n);
        if(rx_.size()<2) return;
        const std::size_t size=rx_[0]|(std::size_t(rx_[1])<<8);
        if(size<(request_.operation==stream::next?14u:26u) || size>(request_.operation==stream::next?stream::max_reply_bytes:fetch_limit) || rx_.size()>size+2) { fail(core);return; }
        if(rx_.size()<size+2) return;
        if(std::memcmp(rx_.data()+2,tx_.data()+2,header_size)) { fail(core);return; }
        const uint16_t status=uint16_t(rx_[14])|(uint16_t(rx_[15])<<8);
        const bool accepted=core.complete(request_.ticket,status,{rx_.begin()+16,rx_.end()});
        active_=false;tx_.clear();rx_.clear();sent_=0;
        // A timed-out OPEN can have created a handle. Reap only this FILE session.
        if(!accepted) reset();
    }
};
}}
#endif
