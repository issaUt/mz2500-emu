// One range request. Only one unconsumed 512-byte data block is retained.
// No speculative next read: ACK releases the buffer, the next READ requests it.
void Core::arm_file_stream(uint16_t phase) {
    auto& st=file_stream_;
    st.phase=phase;st.need_backend=true;st.running=false;st.has_deadline=false;
    ++st.ticket.continuation;
    st.accepted_us=now_;
    const auto* spec=service(st.ticket.service);
    const uint64_t timeout=spec?spec->timeout_us:config_.job_timeout_us;
    if(timeout){
        if(!add_time(now_,timeout,st.deadline)){
            st.failure=service_timed_out;st.need_backend=false;return;
        }
        st.has_deadline=true;
    }
}
std::vector<uint8_t> Core::file_stream_terminal() const {
    std::vector<uint8_t> out;put16(out,file_stream_.failure);
    put32(out,file_stream_.delivered);put16(out,file_stream_.cancelling?1:0);return out;
}
void Core::execute_file_stream(Command cmd) {
    if(!config_.file_stream){reply(Result::BadCommand,{});return;}
    if(exhausted_){reply(Result::EpochExhausted,{});return;}
    if(cmd==Command::FileStreamBegin){
        if(file_stream_.active){reply(Result::BusyMode,{});return;}
        Header h;
        if(frame_.size()!=36 || !decode(frame_,h) || h.service!=0x4649 || h.operation!=50 || !h.request_id){
            reply(Result::BadFrame,{});return;
        }
        if(h.epoch!=epoch_){reply(Result::StaleEpoch,{});return;}
        auto* s=service(h.service);
        if(!s){reply(Result::NoService,{});return;}
        if(h.request_id<=s->last_id){reply(Result::DuplicateId,{});return;}
        if(job_count(h.service)){reply(Result::QueueFull,{});return;}
        if(frame_[12]!=1 || frame_[13] || frame_[14] || frame_[15]){reply(Result::BadFrame,{});return;}
        const uint32_t start=get32(frame_,28),total=get32(frame_,32);
        if(uint64_t(start)+total>0xffffffffu){reply(Result::BadLength,{});return;}
        FileStream st;st.active=true;st.ticket=ticket_of(h,device_index_);
        st.start=start;st.total=total;
        st.begin.assign(frame_.begin()+12,frame_.end());st.prefix.assign(frame_.begin()+12,frame_.begin()+28);
        file_stream_=std::move(st);s->last_id=h.request_id;arm_file_stream(50);
        reply(Result::Ok,{});return;
    }
    if(!frame_.empty()){reply(Result::BadLength,{});return;}
    auto& st=file_stream_;
    if(!st.active){reply(Result::NoJob,{});return;}
    if(cmd==Command::FileStreamStop){
        st.cancelling=true;
        if(st.stopped){ack_action_=AckAction::FileEnd;reply(Result::Ok,file_stream_terminal());return;}
        if(!st.running && !st.need_backend){st.data.clear();st.ready=false;arm_file_stream(52);}
        reply(Result::InProgress,{});return;
    }
    if(st.failure){reply(Result::FileStreamError,file_stream_terminal());return;}
    if(st.cancelling){reply(Result::BusyMode,{});return;}
    if(st.ready){
        ack_action_=AckAction::FileData;reply(Result::Ok,st.data);return;
    }
    if(st.begun && st.delivered==st.total){
        ack_action_=AckAction::FileEnd;reply(Result::FileStreamEnd,file_stream_terminal());return;
    }
    if(st.begun && !st.running && !st.need_backend)arm_file_stream(51);
    reply(Result::InProgress,{});
}
bool Core::complete_file_stream(const Ticket& key,uint16_t result,const std::vector<uint8_t>& bytes) {
    auto& st=file_stream_;
    if(!st.active || !st.running || !(st.ticket==key))return false;
    st.running=false;st.has_deadline=false;
    const uint16_t phase=st.phase;
    if(phase==52){
        if(!st.failure && result)st.failure=result;
        st.stopped=true;st.data.clear();st.ready=false;return true;
    }
    if(result){st.failure=result;return true;}
    if(phase==50){
        if(bytes.size()!=20 || bytes[0]!=1 || bytes[1] || get16(bytes,2)!=8 ||
           get32(bytes,4)!=get32(st.begin,4) || bytes[12]!=1 || bytes[13] ||
           get16(bytes,14)!=512 || get32(bytes,16)!=st.total){st.failure=0x7e02;return true;}
        st.begun=true;
    }else if(phase==51){
        const std::size_t expected=(std::min)(uint32_t(512),st.total-st.fetched);
        if(!expected || bytes.size()!=expected){st.failure=0x7e02;return true;}
        st.fetched+=uint32_t(bytes.size());
        if(!st.cancelling){st.data=bytes;st.ready=true;}
    }else{st.failure=0x7e02;return true;}
    if(st.cancelling)arm_file_stream(52);
    return true;
}
