#ifndef EXPERIMENTAL_MZ2500_MIDI_BATCH_H
#define EXPERIMENTAL_MZ2500_MIDI_BATCH_H
#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>
#include "midi_message.h"

namespace mzpico {
// LOCAL admission/progress only, never remote MIDI or audible completion.
class MidiBatch {
public:
    static constexpr unsigned max_events = 64, max_messages = 8, ledger_capacity = 8;
    enum Code : uint16_t {
        Accepted = 0, NotConnected = 0x9101, Full = 0x9102, BadMessage = 0x9103,
        StaleGeneration = 0x9104, Conflict = 0x9105, RetiredUnknown = 0x9106,
        BusyLegacy = 0x9107, NoBatch = 0x9109, Exhausted = 0x910a,
        DeliveryUnknown = 0x910b
    };
    enum State : uint8_t { Missing = 0, Queued = 1, Written = 2, Unknown = 3, Canceled = 4 };
    explicit MidiBatch(unsigned capacity = 64, uint32_t seed = 1) : capacity_(capacity), seed_(seed) {
        if(!capacity || capacity > max_events || !seed) throw std::invalid_argument("MIDI batch bounds");
        reset();
    }
    void reset() {
        generation_ = seed_; highwater_ = 0; head_ = used_ = handed_ = 0;
        bound_ = connected_ = exhausted_ = legacy_pending_ = last_flush_ = false;
        sticky_ = 0; lost_ = canceled_ = 0;
        for(auto& record : ledger_) record = Record();
    }
    // State load is a new transport session, never a replay of external MIDI.
    bool reset_for_restore(uint32_t generation) {
        if(!generation) return false;
        seed_ = generation; reset(); return true;
    }
    uint32_t generation() const { return generation_; }
    unsigned capacity() const { return capacity_; }
    unsigned pending() const { return used_; }
    unsigned handed_pending() const { return handed_; }
    bool bound() const { return bound_; }
    bool connected() const { return connected_; }
    uint64_t front_accepted_us() const { return used_ ? fifo_[head_].accepted_us : 0; }
    void legacy_pending(bool value) { legacy_pending_ = value; }
    void connection(bool value) {
        if(connected_ && !value) {
            lost_ = uint8_t(used_); sticky_ = DeliveryUnknown;
            invalidate();
        }
        connected_ = value && !exhausted_;
    }
    // Expose only the first framed message, retaining partial-write position.
    bool front(const uint8_t*& data, unsigned& size) const {
        if(!connected_ || !used_) return false;
        const auto& event = fifo_[head_];
        data = event.bytes.data()+event.offset; size = event.length-event.offset;
        return true;
    }
    // Handoff copies data to a bounded worker queue, not to the pipe.
    bool handoff_front(const uint8_t*& data,unsigned& size,uint64_t& accepted_us) const {
        if(!connected_ || handed_>=used_)return false;
        const auto& event=fifo_[(head_+handed_)%capacity_];
        if(event.offset)return false;
        data=event.bytes.data();size=event.length;accepted_us=event.accepted_us;
        return true;
    }
    bool handed_off() {
        if(!connected_ || handed_>=used_)return false;
        ++handed_;return true;
    }
    bool written_handoff(unsigned bytes,uint64_t accepted_us) {
        if(!handed_ || !used_)return false;
        const auto& event=fifo_[head_];
        if(event.offset || event.length!=bytes || event.accepted_us!=accepted_us)return false;
        return sent(bytes);
    }
    bool sent(unsigned bytes) {
        if(!used_ || !bytes) return false;
        auto& event = fifo_[head_];
        if(bytes > unsigned(event.length-event.offset)) return false;
        event.offset = uint8_t(event.offset+bytes);
        if(event.offset == event.length) {
            auto& record = ledger_[event.record];
            ++record.written;
            if(record.written == record.accepted) record.state = Written;
            head_ = (head_+1)%capacity_; --used_;
            if(handed_)--handed_;
        }
        return true;
    }
    // Core checks epoch and command length before this finite, single-owner call.
    std::vector<uint8_t> transact(uint8_t command, uint32_t epoch,
                                  const std::vector<uint8_t>& frame, bool legacy_jobs, uint64_t accepted_us=0) {
        if(frame.size() < 12 || (command != 0x21 && command != 0x22 && command != 0x23) ||
           (command != 0x21 && frame.size() != 12)) return response(epoch,0,BadMessage,nullptr);
        const uint32_t gen = get32(frame,4), id = get32(frame,8);
        Code code = Accepted;
        bool remember_flush = false;
        if(command == 0x23 && last_flush_ && gen == flush_from_ && id == flush_to_ && generation_ == id)
            return std::vector<uint8_t>(flush_reply_.begin(),flush_reply_.end());
        if(gen != generation_) code = StaleGeneration;
        else if(exhausted_) code = Exhausted;
        else if(command == 0x21) code = admit(frame,legacy_jobs || legacy_pending_,accepted_us);
        else if(command == 0x22) {
            if(id && !find(id)) code = id <= highwater_ ? RetiredUnknown : NoBatch;
        } else {
            if(legacy_jobs || legacy_pending_) code = BusyLegacy;
            else if(gen == std::numeric_limits<uint32_t>::max()) code = Exhausted;
            else if(id != gen+1) code = StaleGeneration;
            else {
                canceled_ = uint8_t(used_); lost_ = 0; sticky_ = 0;
                invalidate(); connected_ = false;
                last_flush_ = true; flush_from_ = gen; flush_to_ = id; remember_flush = true;
            }
        }
        // A flush's id is its desired generation, not a batch lookup key.
        auto out = response(epoch,id,code,command == 0x23 ? nullptr : find(id));
        if(remember_flush) std::copy(out.begin(),out.end(),flush_reply_.begin());
        return out;
    }
private:
    struct Event {
        std::array<uint8_t,midi_max_sysex+2> bytes{{}};
        uint8_t length = 0, offset = 0, record = 0;
        uint64_t accepted_us = 0;
    };
    struct Record {
        uint32_t id = 0;
        std::array<uint8_t,45> packet{{}};
        uint8_t packet_size = 0, accepted = 0, written = 0;
        State state = Missing;
    };
    unsigned capacity_, head_ = 0, used_ = 0, handed_ = 0;
    uint32_t seed_, generation_ = 1, highwater_ = 0, flush_from_ = 0, flush_to_ = 0;
    bool bound_ = false, connected_ = false, exhausted_ = false, legacy_pending_ = false, last_flush_ = false;
    uint16_t sticky_ = 0;
    uint8_t lost_ = 0, canceled_ = 0;
    std::array<Event,max_events> fifo_;
    std::array<Record,ledger_capacity> ledger_;
    std::array<uint8_t,32> flush_reply_{{}};
    static uint32_t get32(const std::vector<uint8_t>& in,unsigned at) {
        return uint32_t(in[at]) | (uint32_t(in[at+1])<<8) | (uint32_t(in[at+2])<<16) | (uint32_t(in[at+3])<<24);
    }
    static void put(std::vector<uint8_t>& out,unsigned at,uint32_t n,unsigned size) {
        for(unsigned i=0;i<size;++i) out[at+i] = uint8_t(n>>(8*i));
    }
    Record* find(uint32_t id) {
        if(id) for(auto& record : ledger_) if(record.id == id) return &record;
        return nullptr;
    }
    void invalidate() {
        head_ = used_ = handed_ = 0; bound_ = false; highwater_ = 0; last_flush_ = false;
        for(auto& record : ledger_) record = Record();
        if(generation_ == std::numeric_limits<uint32_t>::max()) exhausted_ = true;
        else ++generation_;
    }
    Code admit(const std::vector<uint8_t>& frame,bool legacy,uint64_t accepted_us) {
        const uint32_t id = get32(frame,8);
        if(frame.size() < 13 || frame.size() > 45 || !id) return BadMessage;
        if(auto* prior = find(id)) {
            return prior->packet_size == frame.size() && std::equal(frame.begin(),frame.end(),prior->packet.begin())
                ? Accepted : Conflict;
        }
        if(id <= highwater_) return RetiredUnknown;
        const unsigned count = frame[12];
        if(!count || count > max_messages) return BadMessage;
        std::array<Event,max_messages> staged;
        unsigned pos = 13;
        for(unsigned i=0;i<count;++i) {
            if(pos >= frame.size()) return BadMessage;
            const unsigned length = frame[pos++];
            if(frame.size()-pos < length || !valid_midi_message(frame.data()+pos,length)) return BadMessage;
            staged[i].length = uint8_t(length+2); staged[i].bytes[0] = uint8_t(length);
            staged[i].accepted_us = accepted_us;
            for(unsigned b=0;b<length;++b) staged[i].bytes[b+2] = frame[pos+b];
            pos += length;
        }
        if(pos != frame.size()) return BadMessage;
        if(legacy) return BusyLegacy;
        if(!connected_) return NotConnected;
        if(count > capacity_-used_) return Full;
        unsigned index = ledger_capacity;
        for(unsigned i=0;i<ledger_capacity;++i) if(!ledger_[i].id) { index=i; break; }
        if(index == ledger_capacity) {
            for(unsigned i=0;i<ledger_capacity;++i)
                if(ledger_[i].state == Written && (index == ledger_capacity || ledger_[i].id < ledger_[index].id)) index=i;
        }
        if(index == ledger_capacity) return Full;
        // Commit uses only preallocated records/events: no allocations or sender callbacks.
        auto& record = ledger_[index]; record = Record();
        record.id=id; record.packet_size=uint8_t(frame.size()); record.accepted=uint8_t(count); record.state=Queued;
        std::copy(frame.begin(),frame.end(),record.packet.begin());
        for(unsigned i=0;i<count;++i) {
            staged[i].record=uint8_t(index); fifo_[(head_+used_+i)%capacity_]=staged[i];
        }
        used_+=count; highwater_=id; bound_=true;
        return Accepted;
    }
    std::vector<uint8_t> response(uint32_t epoch,uint32_t id,Code code,const Record* record) const {
        std::vector<uint8_t> out(32,0);
        put(out,0,epoch,4); put(out,4,generation_,4); put(out,8,id,4); put(out,12,code,2);
        out[14]=uint8_t((bound_?1:0)|(connected_?2:0)|(exhausted_?128:0));
        if(record && code != StaleGeneration && code != Conflict) {
            out[15]=record->state; out[16]=record->accepted; out[17]=record->written;
        } else if(!id || code == StaleGeneration) { out[18]=lost_; out[19]=canceled_; }
        put(out,20,used_,2); put(out,22,capacity_,2); out[24]=max_messages;
        for(const auto& r : ledger_) if(r.id) ++out[25];
        put(out,26,sticky_,2); put(out,28,highwater_,4);
        return out;
    }
};
}
#endif
