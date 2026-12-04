#include "pico_core.h"
#include <algorithm>
#include <limits>
#include <stdexcept>

namespace mzpico {
bool Core::running(const Ticket& ticket) const {
    if(file_stream_.active && file_stream_.running && file_stream_.ticket==ticket)return true;
    for(const auto& job : jobs_)
        if(job.used && job.ticket == ticket) return job.state == JobState::Running;
    return false;
}
namespace {
void put16(std::vector<uint8_t>& out, uint16_t n) {
    out.push_back(uint8_t(n)); out.push_back(uint8_t(n >> 8));
}
void put32(std::vector<uint8_t>& out, uint32_t n) {
    put16(out, uint16_t(n)); put16(out, uint16_t(n >> 16));
}
uint16_t get16(const std::vector<uint8_t>& in, std::size_t at) {
    return uint16_t(uint16_t(in[at]) | (uint16_t(in[at + 1]) << 8));
}
uint32_t get32(const std::vector<uint8_t>& in, std::size_t at) {
    return uint32_t(get16(in, at)) | (uint32_t(get16(in, at + 2)) << 16);
}
bool add_time(uint64_t a, uint64_t b, uint64_t& out) {
    if(b > std::numeric_limits<uint64_t>::max() - a) return false;
    out = a + b;
    return true;
}
Ticket ticket_of(const Header& h, uint8_t device) {
    Ticket t; t.device = device; t.epoch = h.epoch; t.request_id = h.request_id; t.service = h.service;
    return t;
}
}

bool Ticket::operator==(const Ticket& other) const {
    return device == other.device && epoch == other.epoch && request_id == other.request_id && service == other.service && continuation == other.continuation;
}
std::vector<uint8_t> encode(const Header& h, const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> out;
    out.reserve(header_size + payload.size());
    put32(out, h.epoch); put32(out, h.request_id); put16(out, h.service); put16(out, h.operation);
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}
bool decode(const std::vector<uint8_t>& bytes, Header& h) {
    if(bytes.size() < header_size) return false;
    h.epoch = get32(bytes, 0); h.request_id = get32(bytes, 4);
    h.service = get16(bytes, 8); h.operation = get16(bytes, 10);
    return true;
}

Core::Core(const Config& config, uint8_t index)
    : config_(config), device_index_(index), epoch_(config.epoch_seed) {
    if(index > 1 || config.frame_capacity < 32 || config.frame_capacity > max_frame_size ||
       !config.epoch_seed || config.services.size() > max_services ||
       !config.job_capacity || config.job_capacity > max_job_capacity)
        throw std::invalid_argument("invalid experimental Pico configuration");
    std::size_t total = 0;
    for(const auto& spec : config.services) {
        if(!spec.id || !spec.slot_capacity || spec.slot_capacity > config.job_capacity || service(spec.id))
            throw std::invalid_argument("invalid or duplicate service");
        total += spec.slot_capacity;
        if(total > config.job_capacity) throw std::invalid_argument("job capacity exceeds profile bound");
        services_.push_back(Service{spec.id, spec.slot_capacity, spec.diagnostic, 0, spec.timeout_us?spec.timeout_us:config.job_timeout_us});
    }
    if(config.short_float && (!service(0x4650) || service(0x4650)->diagnostic))
        throw std::invalid_argument("SHORT_FLOAT requires non-diagnostic FLOAT4650 service");
    if(config.float_wide && !config.short_float)
        throw std::invalid_argument("FLOAT8 requires an explicit short handler");
    if(config.device_control && config.frame_capacity<control::max_reply_size)
        throw std::invalid_argument("device control requires capacity128");
    if(config.service_query && (!config.service_state || config.frame_capacity<44))
        throw std::invalid_argument("service query requires ServiceState and capacity44");
    if(config.midi_batch) {
        if(config.frame_capacity < 64 || !service(0x4d49) || service(0x4d49)->diagnostic)
            throw std::invalid_argument("batch requires capacity64 and real MIDI service");
        midi_batch_.reset(new MidiBatch(config.midi_fifo_capacity));
    }
    if(config.file_stream && (!service(0x4649) || config.frame_capacity<526))
        throw std::invalid_argument("FILE stream requires capacity526 and FILE service");
    jobs_.resize(config.job_capacity);
    tx_.reserve(config.frame_capacity);
    frame_.reserve(config.frame_capacity);
    response_.reserve(config.frame_capacity);
}

void Core::fault(Fault value) { if(fault_ == Fault::None) fault_ = value; }
Core::Service* Core::service(uint16_t id) {
    for(auto& s : services_) if(s.id == id) return &s;
    return nullptr;
}
Core::Job* Core::job(const Ticket& ticket) {
    for(auto& j : jobs_) if(j.used && j.ticket == ticket) return &j;
    return nullptr;
}
std::size_t Core::job_count(uint16_t id) const {
    std::size_t count = (id==0x4649 && file_stream_.active && (file_stream_.running || file_stream_.need_backend))?1:0;
    for(const auto& j : jobs_) if(j.used && j.ticket.service == id) ++count;
    return count;
}
bool Core::state_transfer_pending(uint16_t id) const {
    const auto command = static_cast<Command>(command_);
    if (id == 0x4649 && (transfer_busy_ || file_stream_.active)) return true;
    if (id == 0x4d49 && transfer_busy_ && (command == Command::Submit || command == Command::MidiBatch)) return true;
    for (const auto& job : jobs_)
        if (job.used && job.ticket.service == id && job.state != JobState::Done) return true;
    return false;
}
bool Core::can_collect() const { return !transfer_busy_ && !response_pending_; }
uint8_t Core::status() const {
    uint8_t out = 0;
    if(can_collect() && tx_length_ <= config_.frame_capacity && tx_.size() < tx_length_) out |= TxReady;
    if(response_pending_ && response_pos_ < response_.size()) out |= RxReady;
    if(transfer_busy_) out |= XferBusy;
    if(response_pending_) out |= ResponsePending;
    if(fault_ != Fault::None) out |= Error;
    for(const auto& j : jobs_) if(j.used && j.state == JobState::Done) { out |= JobReady; break; }
    return out;
}

uint8_t Core::read(uint8_t offset) {
    switch(offset) {
    case 0:
        if(!response_pending_ || response_pos_ >= response_.size()) {
            fault(Fault::Underflow); return 0xff;
        }
        return response_[response_pos_++];
    case 1: return status();
    case 2: return uint8_t(result_);
    case 3: return uint8_t(response_.size());
    case 4: return uint8_t(response_.size() >> 8);
    case 5: return 0x50;
    case 6: return 1;
    case 7: return uint8_t(fault_);
    default: return 0xff;
    }
}

void Core::write(uint8_t offset, uint8_t value) {
    if(offset == 1) {
        if(value == Reset) reset();
        else if(value == Ack) ack();
        else if(value == ClearError) { if(!exhausted_) fault_ = Fault::None; }
        else fault(Fault::BadControl);
        return;
    }
    if(offset >= 5) { fault(Fault::ReadOnly); return; }
    if(!can_collect()) { fault(Fault::WrongPhase); return; }
    switch(offset) {
    case 0:
        if(tx_length_ > config_.frame_capacity || tx_.size() >= tx_length_ || tx_.size() >= config_.frame_capacity)
            fault(Fault::Overflow);
        else tx_.push_back(value);
        break;
    case 2: start(value); break;
    case 3:
    case 4:
        if(!tx_.empty()) { fault(Fault::WrongPhase); break; }
        if(offset == 3) tx_length_ = uint16_t((tx_length_ & 0xff00) | value);
        else tx_length_ = uint16_t((tx_length_ & 0x00ff) | (uint16_t(value) << 8));
        break;
    default: break;
    }
}

void Core::start(uint8_t value) {
    command_ = value;
    frame_length_ = tx_length_;
    frame_.swap(tx_);
    tx_.clear();
    tx_length_ = 0;
    result_ = Result::InProgress;
    ack_action_ = AckAction::None;
    transfer_busy_ = true;
    if(!add_time(now_, config_.transfer_delay_us, transfer_deadline_)) {
        reply(Result::TimeRange, {}); return;
    }
    if(!config_.hold_transfer && transfer_deadline_ <= now_) execute();
}
void Core::reply(Result result, const std::vector<uint8_t>& bytes) {
    if(bytes.size() > config_.frame_capacity) throw std::logic_error("unbounded response");
    result_ = result;
    response_ = bytes;
    response_pos_ = 0;
    response_pending_ = true;
    transfer_busy_ = false;
    frame_.clear();
}

void Core::execute() {
    if(frame_length_ > config_.frame_capacity || frame_.size() != frame_length_) {
        reply(Result::BadLength, {}); return;
    }
    const Command cmd = Command(command_);
    if(cmd==Command::FileStreamBegin || cmd==Command::FileStreamRead || cmd==Command::FileStreamStop){
        execute_file_stream(cmd);return;
    }
    if(cmd == Command::Info) {
        if(!frame_.empty()) { reply(Result::BadLength, {}); return; }
        std::vector<uint8_t> info{'P','C','I','O',1,0,device_index_,uint8_t(0x80 | (exhausted_ ? 1 : 0))};
        put32(info, epoch_);
        put16(info, uint16_t(config_.frame_capacity));
        put16(info, uint16_t(config_.frame_capacity - header_size));
        put16(info, uint16_t(config_.frame_capacity - header_size - 2));
        info.push_back(uint8_t(max_services)); info.push_back(uint8_t(services_.size()));
        put32(info, 0x0f | (config_.short_float ? 0x10 : 0) | (midi_batch_ ? 0x20 : 0) |
                    (config_.float_wide ? 0x40 : 0) | (config_.service_state ? capability_service_state : 0) |
                    (config_.device_control ? control::capability : 0) |
                    (config_.service_query ? capability_service_query : 0) |
                    (config_.file_stream ? capability_file_stream : 0));
        uint16_t total = 0; for(const auto& s : services_) total += s.slot_capacity;
        put16(info, total); put16(info, uint16_t(config_.job_capacity));
        if(midi_batch_) {
            put16(info,uint16_t(midi_batch_->capacity()));
            info.push_back(uint8_t(MidiBatch::max_messages)); info.push_back(uint8_t(MidiBatch::ledger_capacity));
        } else put32(info, 0);
        reply(Result::Ok, info); return;
    }
    if(cmd == Command::DeviceControl) {
        if(!config_.device_control){reply(Result::BadCommand,{});return;}
        if(exhausted_){reply(Result::EpochExhausted,{});return;}
        if(!control::valid_request_size(frame_)){reply(Result::BadLength,{});return;}
        if(get32(frame_,0)!=epoch_){reply(Result::StaleEpoch,{});return;}
        control::Request request;
        if(!control::decode(frame_,request)){reply(Result::BadFrame,{});return;}
        if(!service(request.target)){reply(Result::NoService,{});return;}
        const auto out=config_.device_control(frame_);
        if(!control::valid_reply(frame_,out)){reply(Result::BadFrame,{});return;}
        reply(Result::Ok,out);return;
    }
    if(cmd == Command::ShortFloat) {
        if(!config_.short_float) { reply(Result::BadCommand, {}); return; }
        if(exhausted_) { reply(Result::EpochExhausted, {}); return; }
        if(frame_.size() < 7 || frame_.size() > (config_.float_wide ? 23u : 17u)) {
            reply(Result::BadLength, {}); return;
        }
        if(get32(frame_, 0) != epoch_) { reply(Result::StaleEpoch, {}); return; }
        const uint16_t operation = frame_[4];
        const std::vector<uint8_t> operands(frame_.begin()+5, frame_.end());
        const auto outcome = config_.short_float(operation, operands);
        if(outcome.bytes.size() > (config_.float_wide ? 8u : 5u)) { reply(Result::BadLength, {}); return; }
        std::vector<uint8_t> data; put16(data, outcome.status);
        if(!outcome.status) data.insert(data.end(), outcome.bytes.begin(), outcome.bytes.end());
        reply(Result::Ok, data); return;
    }
    if(cmd == Command::ServiceState && !config_.service_state) {
        reply(Result::BadCommand, {}); return;
    }
    if(cmd != Command::Echo && cmd != Command::Services && cmd != Command::ServiceState && cmd != Command::Submit &&
       cmd != Command::MidiBatch && cmd != Command::MidiStatus && cmd != Command::MidiFlush &&
       cmd != Command::Poll && cmd != Command::Fetch && cmd != Command::Cancel) {
        reply(Result::BadCommand, {}); return;
    }
    Header h;
    if(cmd == Command::MidiBatch || cmd == Command::MidiStatus || cmd == Command::MidiFlush) {
        if(!midi_batch_) { reply(Result::BadCommand,{}); return; }
        if(exhausted_) { reply(Result::EpochExhausted,{}); return; }
        if(frame_.size() < 12 || (cmd != Command::MidiBatch && frame_.size() != 12)) {
            reply(Result::BadLength,{}); return;
        }
        if(get32(frame_,0) != epoch_) { reply(Result::StaleEpoch,{}); return; }
        reply(Result::Ok,midi_batch_->transact(command_,epoch_,frame_,job_count(0x4d49) != 0,now_));
        return;
    }
    if(!decode(frame_, h)) { reply(Result::BadFrame, {}); return; }
    auto answer_data = [&](Result result, const std::vector<uint8_t>& data) {
        reply(result, encode(h, data));
    };
    auto answer = [&](Result result) { answer_data(result, {}); };
    if(exhausted_) { answer(Result::EpochExhausted); return; }
    if(h.epoch != epoch_) { answer(Result::StaleEpoch); return; }
    if(cmd == Command::Echo) {
        if(h.service || h.operation) { answer(Result::BadFrame); return; }
        // reply() clears frame_; make a separate immutable response first.
        const auto echo = frame_;
        reply(Result::Ok, echo); return;
    }
    if(cmd == Command::Services) {
        if(h.service || h.operation || frame_.size() != header_size + 2) {
            answer(Result::BadLength); return;
        }
        const std::size_t cursor = get16(frame_, header_size);
        if(cursor > services_.size()) { answer(Result::BadLength); return; }
        const std::size_t count = std::min((config_.frame_capacity - header_size - 4) / 6, services_.size() - cursor);
        std::vector<uint8_t> data;
        put16(data, cursor + count == services_.size() ? 0xffff : uint16_t(cursor + count));
        put16(data, uint16_t(count));
        for(std::size_t i = cursor; i < cursor + count; ++i) {
            put16(data, services_[i].id); put16(data, services_[i].slot_capacity);
            put16(data, (services_[i].diagnostic ? 1 : 0) |
                        (config_.short_float && services_[i].id == 0x4650 ? 2 : 0) |
                        (config_.float_wide && services_[i].id == 0x4650 ? 8 : 0));
            if(midi_batch_ && services_[i].id == 0x4d49) data[data.size()-2] |= 4;
        }
        answer_data(Result::Ok, data); return;
    }
    if(cmd == Command::ServiceState) {
        if(frame_.size() != header_size) { answer(Result::BadLength); return; }
        if(h.request_id || h.operation>1) { answer(Result::BadFrame); return; }
        const Service* s = service(h.service);
        if(!s) { answer(Result::NoService); return; }
        if(h.operation==1){
            if(!config_.service_query){answer(Result::BadCommand);return;}
            const auto data=config_.service_query(h.service);
            if(data.empty()){answer(Result::BadCommand);return;}
            if(data.size()>config_.frame_capacity-header_size){answer(Result::BadLength);return;}
            answer_data(Result::Ok,data);return;
        }
        const bool exhausted = s->last_id == std::numeric_limits<uint32_t>::max();
        std::vector<uint8_t> data{1, uint8_t(exhausted ? 1 : 0)};
        put32(data, s->last_id);
        put16(data, uint16_t(job_count(h.service)));
        put16(data, s->slot_capacity);
        // Snapshot only: do not allocate IDs, retire jobs, or reset another service.
        answer_data(Result::Ok, data); return;
    }
    Service* s = service(h.service);
    if(!s) { answer(Result::NoService); return; }
    if(!h.request_id) { answer(Result::BadFrame); return; }
    const Ticket key = ticket_of(h, device_index_);
    if(cmd == Command::Submit) {
        if(midi_batch_ && h.service == 0x4d49 && midi_batch_->bound()) { answer(Result::BusyMode); return; }
        if(h.request_id <= s->last_id) { answer(Result::DuplicateId); return; }
        if(job_count(h.service) >= s->slot_capacity) { answer(Result::QueueFull); return; }
        uint64_t deadline = 0;
        if(s->timeout_us && !add_time(now_, s->timeout_us, deadline)) {
            answer(Result::TimeRange); return;
        }
        Job* available = nullptr;
        for(auto& j : jobs_) if(!j.used) { available = &j; break; }
        if(!available) { answer(Result::QueueFull); return; }
        *available = Job();
        available->used = true; available->ticket = key; available->operation = h.operation;
        available->accepted_us = now_;
        available->has_deadline = s->timeout_us != 0; available->deadline = deadline;
        available->input.assign(frame_.begin() + header_size, frame_.end());
        s->last_id = h.request_id; // Retained even after FETCH/CANCEL to prevent re-execution.
        answer(Result::Ok); return;
    }
    if(h.operation || frame_.size() != header_size) { answer(Result::BadFrame); return; }
    Job* target = job(key);
    if(!target) { answer(Result::NoJob); return; }
    if(cmd == Command::Poll) {
        std::vector<uint8_t> data{uint8_t(target->state)};
        put16(data, target->result); put16(data, uint16_t(target->output.size()));
        answer_data(Result::Ok, data); return;
    }
    if(cmd == Command::Fetch) {
        if(target->state != JobState::Done) { answer(Result::Pending); return; }
        std::vector<uint8_t> data; put16(data, target->result);
        data.insert(data.end(), target->output.begin(), target->output.end());
        ack_action_ = AckAction::Fetch; ack_ticket_ = key;
        answer_data(Result::Ok, data); return;
    }
    if(target->state == JobState::Done) { answer(Result::AlreadyDone); return; }
    if(target->state != JobState::Pending) { answer(Result::NotCancelable); return; }
    target->state = JobState::CancelPending;
    ack_action_ = AckAction::Cancel; ack_ticket_ = key;
    answer(Result::Ok);
}

void Core::ack() {
    if(!response_pending_ || response_pos_ != response_.size()) { fault(Fault::WrongPhase); return; }
    if(ack_action_==AckAction::FileData){
        if(!file_stream_.active || !file_stream_.ready)throw std::logic_error("stream ACK without data");
        file_stream_.delivered+=uint32_t(file_stream_.data.size());file_stream_.data.clear();file_stream_.ready=false;
    }else if(ack_action_==AckAction::FileEnd){file_stream_=FileStream();
    }else if(ack_action_ != AckAction::None) {
        Job* target = job(ack_ticket_);
        if(!target) throw std::logic_error("ACK refers to missing job");
        *target = Job();
    }
    ack_action_ = AckAction::None;
    response_.clear(); response_pos_ = 0; response_pending_ = false;
}
bool Core::reset() {
    file_stream_=FileStream();
    if(midi_batch_) midi_batch_->reset();
    tx_.clear(); frame_.clear(); response_.clear();
    tx_length_ = frame_length_ = 0; response_pos_ = 0;
    transfer_busy_ = response_pending_ = false; ack_action_ = AckAction::None;
    result_ = Result::Ok; fault_ = Fault::None;
    for(auto& j : jobs_) j = Job();
    for(auto& s : services_) s.last_id = 0;
    if(exhausted_ || epoch_ == std::numeric_limits<uint32_t>::max()) {
        exhausted_ = true; fault_ = Fault::EpochExhausted; return false;
    }
    ++epoch_;
    return true;
}
bool Core::advance_to(uint64_t now_us) {
    if(now_us < now_) { fault(Fault::ClockReversed); return false; }
    now_ = now_us;
    if(transfer_busy_ && !config_.hold_transfer && now_ >= transfer_deadline_) {
        // Acceptance time must not depend on how late a caller polls the core.
        const uint64_t target = now_;
        now_ = transfer_deadline_;
        expire_jobs(now_);
        execute();
        now_ = target;
    }
    expire_jobs(now_);
    return true;
}
void Core::expire_jobs(uint64_t time) {
    if(file_stream_.active && file_stream_.has_deadline && time>=file_stream_.deadline &&
       (file_stream_.need_backend || file_stream_.running)){
        file_stream_.failure=service_timed_out;file_stream_.need_backend=false;file_stream_.running=false;
        file_stream_.has_deadline=false;file_stream_.data.clear();file_stream_.ready=false;
    }
    for(auto& j : jobs_) {
        if(j.used && j.has_deadline && time >= j.deadline &&
           (j.state == JobState::Pending || j.state == JobState::Running)) {
            j.state = JobState::Done; j.result = service_timed_out;
            j.input.clear(); j.output.clear();
        }
    }
}
bool Core::next_deadline(uint64_t& deadline) const {
    bool found = false;
    auto add = [&](uint64_t n) { if(!found || n < deadline) { deadline = n; found = true; } };
    if(transfer_busy_ && !config_.hold_transfer) add(transfer_deadline_);
    if(file_stream_.active && file_stream_.has_deadline)add(file_stream_.deadline);
    for(const auto& j : jobs_)
        if(j.used && j.has_deadline && (j.state == JobState::Pending || j.state == JobState::Running)) add(j.deadline);
    return found;
}
bool Core::take_pending(uint16_t id, Request& out) {
    if(id==0x4649 && file_stream_.active && file_stream_.running)return false;
    Job* selected = nullptr;
    for(auto& j : jobs_) {
        if(!j.used || j.ticket.service != id) continue;
        if(j.state == JobState::Running) return false; // Ordered, one running job per service.
        if(j.state == JobState::Pending && (!selected || j.ticket.request_id < selected->ticket.request_id)) selected = &j;
    }
    if(!selected){
        auto& st=file_stream_;
        if(id!=0x4649 || !st.active || !st.need_backend)return false;
        st.need_backend=false;st.running=true;
        out.ticket=st.ticket;out.operation=st.phase;out.accepted_us=st.accepted_us;
        out.payload=st.phase==50?st.begin:st.prefix;
        if(st.phase==51)put32(out.payload,st.start+st.fetched);
        return true;
    }
    selected->state = JobState::Running;
    out.ticket = selected->ticket; out.operation = selected->operation; out.payload = selected->input;
    out.accepted_us = selected->accepted_us;
    return true;
}
bool Core::complete(const Ticket& key, uint16_t service_result, const std::vector<uint8_t>& payload) {
    if(exhausted_ || key.device != device_index_ || key.epoch != epoch_) return false;
    if(file_stream_.active && file_stream_.running && file_stream_.ticket==key)
        return complete_file_stream(key,service_result,payload);
    Job* target = job(key);
    if(!target || target->state != JobState::Running) return false;
    target->state = JobState::Done;
    target->input.clear();
    if(payload.size() > config_.frame_capacity - header_size - 2) {
        target->result = service_output_too_large; target->output.clear();
    } else {
        target->result = service_result; target->output = payload;
    }
    return true;
}

#include "file_stream_core.inc"

bool Bus::enable(std::size_t slot, const Config& config) {
    if(slot >= devices_.size() || devices_[slot] || config.epoch_seed <= last_epoch_[slot]) return false;
    try {
        std::unique_ptr<Core> candidate(new Core(config, uint8_t(slot)));
        candidate->advance_to(now_);
        devices_[slot] = std::move(candidate);
        return true;
    } catch(const std::invalid_argument&) { return false; }
}
void Bus::disable(std::size_t slot) {
    if(slot >= devices_.size() || !devices_[slot]) return;
    last_epoch_[slot] = devices_[slot]->epoch();
    devices_[slot].reset();
}
Core* Bus::device(std::size_t slot) { return slot < devices_.size() ? devices_[slot].get() : nullptr; }
Core* Bus::route(uint32_t address) {
    const uint8_t port = uint8_t(address);
    if((port & 0xf8) == 0x80) return device(0);
    if((port & 0xf8) == 0x90) return device(1);
    return nullptr;
}
bool Bus::advance_to(uint64_t now_us) {
    bool reversed = now_us < now_;
    for(const auto& d : devices_) if(d && now_us < d->now()) reversed = true;
    if(reversed) {
        for(auto& d : devices_) if(d && now_us < d->now()) d->advance_to(now_us);
        return false;
    }
    now_ = now_us;
    for(auto& d : devices_) if(d) d->advance_to(now_us);
    return true;
}
uint8_t Bus::read_io8(uint32_t address, uint64_t now_us) {
    if(!advance_to(now_us)) return 0xff;
    Core* d = route(address);
    return d ? d->read(uint8_t(address & 7)) : 0xff;
}
void Bus::write_io8(uint32_t address, uint8_t value, uint64_t now_us) {
    if(!advance_to(now_us)) return;
    if(Core* d = route(address)) d->write(uint8_t(address & 7), value);
}
}
