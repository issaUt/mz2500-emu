#include "file_host.h"
#include "transaction.h"
#include "text.h"
#include "../stream_protocol.h"
#include <algorithm>
#include <limits>

namespace mzfile {
uint16_t u16(const Bytes& b,size_t p){require(p<=b.size() && b.size()-p>=2);return uint16_t(b[p]|uint16_t(b[p+1])<<8);}
uint32_t u32(const Bytes& b,size_t p){return u16(b,p)|(uint32_t(u16(b,p+2))<<16);}
void put16(Bytes& b,uint16_t n){b.push_back(uint8_t(n));b.push_back(uint8_t(n>>8));}
void put32(Bytes& b,uint32_t n){put16(b,uint16_t(n));put16(b,uint16_t(n>>16));}
static uint32_t codepoint(const Bytes& b,size_t& p){
    require(p<b.size(),NameError);uint32_t c=b[p++];unsigned n=0;uint32_t minimum=0;
    if(c<0x80)return c;
    if(c>=0xc2 && c<=0xdf){n=1;minimum=0x80;c&=31;}
    else if(c>=0xe0 && c<=0xef){n=2;minimum=0x800;c&=15;}
    else if(c>=0xf0 && c<=0xf4){n=3;minimum=0x10000;c&=7;}
    else throw Error(NameError);
    require(n<=b.size()-p,NameError);
    for(unsigned i=0;i<n;++i){auto v=b[p++];require((v&0xc0)==0x80,NameError);c=(c<<6)|(v&63);}
    require(c>=minimum && c<=0x10ffff && !(c>=0xd800 && c<=0xdfff),NameError);return c;
}
static std::string lower(std::string s){for(auto& c:s)if(c>='A' && c<='Z')c=char(c-'A'+'a');return s;}
bool internal(const std::string& s){return casefold(s).compare(0,12,".mz2500-file")==0;}
std::string path(const Bytes& raw,bool allow_root){
    require(raw.size()<=1024,NameError);
    if(raw.empty() && allow_root)return ".";
    require(!raw.empty() && raw[0]!='/',NameError);
    for(size_t p=0;p<raw.size();){auto c=codepoint(raw,p);require(c>=32 && !(c>=127 && c<=159) && c!='\\' && c!=':',NameError);}
    std::string text(raw.begin(),raw.end());size_t p=0;
    while(p<=text.size()){
        auto q=text.find('/',p);if(q==std::string::npos)q=text.size();auto part=text.substr(p,q-p);
        require(!part.empty() && part!="." && part!=".." && part.back()!='.' && part.back()!=' ',NameError);
        auto stem=lower(part.substr(0,part.find('.')));
        require(stem!="con" && stem!="prn" && stem!="aux" && stem!="nul",NameError);
        require(!(stem.size()==4 && (stem.compare(0,3,"com")==0 || stem.compare(0,3,"lpt")==0) && stem[3]>='1' && stem[3]<='9'),NameError);
        require(!internal(part),Denied);
        if(q==text.size())break;
        p=q+1;
    }
    return text;
}
Session::Session(Root& root,Transactions* store):Session(&root,store){}
Session::Session(Root* root,Transactions* store):root_(root),store_(store),scope_(random_key()),generation_(random32()){}
bool Session::busy()const{
    for(const auto& h:handles_)if(h.file)return true;
    return stage_owner_ || target_owner_;
}
void Session::rebind(Root* root,Transactions* store)noexcept{
    root_=root;store_=store;stage_owner_=target_owner_=type_source_owner_=type_dest_owner_=0;stage_total_=0;
    stage_.clear();target_stage_.clear();type_source_.clear();type_dest_.clear();
}
void Session::verify(Handle& h){
    if(h.kind!=1)return;
    if(store_)store_->metadata(*h.file,h.name,&h.verified_stamp);
    else {auto stamp=h.file->stamp();require(h.verified_stamp==stamp,Conflict);h.file->info();}
}
void Session::close_handle(Handle& h){
    if(!stream_handle_.empty() && &h==&handles_[stream_handle_[0]]){
        stream_handle_.clear();stream_ticket_=stream_position_=stream_remaining_=0;
    }
    h.file.reset();h.owner=0;h.kind=0;h.record.clear();h.name.clear();h.pattern.clear();h.cp932=false;h.verified_stamp.clear();
}
Bytes Session::reply(const Bytes& body,uint32_t position,bool eof)const{
    require(body.size()<=116,Range);Bytes out{1,uint8_t(eof)};put16(out,uint16_t(body.size()));
    put32(out,generation_);put32(out,position);out.insert(out.end(),body.begin(),body.end());return out;
}
Session::Handle& Session::handle(const Bytes& token,uint8_t kind){
    require(token.size()==8);auto i=token[0];require(i<10,BadHandle);auto& h=handles_[i];
    require(h.file && token[1]==kind && h.kind==kind && u16(token,2)==h.generation,BadHandle);
    require(u32(token,4)!=0 && u32(token,4)==h.owner,BadOwner);return h;
}
Bytes Session::allocate(std::unique_ptr<File> file,uint8_t kind,uint32_t owner){
    for(unsigned i=kind==1?0:8;i<(kind==1?8u:10u);++i){auto& h=handles_[i];
        if(h.file || h.generation==65535)continue;
        close_handle(h);h.file=std::move(file);h.owner=owner;h.kind=kind;++h.generation;
        if(kind==1)h.verified_stamp=h.file->stamp();
        Bytes out{uint8_t(i),kind};put16(out,h.generation);put32(out,owner);return out;
    }
    throw Error(Full);
}
std::string Session::name(const Bytes& body,bool directory,uint32_t& owner){
    require(body.size()>=6);owner=u32(body,0);require(owner!=0,BadOwner);auto n=u16(body,4);Bytes raw;
    if(n==65535){
        require(body.size()==6 && stage_owner_==owner && stage_.size()==stage_total_);
        raw=stage_;stage_.clear();stage_owner_=0;
    }else{require(body.size()==6u+n);raw=Bytes(body.begin()+6,body.end());}
    return path(raw,directory);
}
Bytes Session::execute(uint16_t op,const Bytes& payload){
    require(payload.size()>=8 && (payload.size()<=128 || (op==mzpico::file::stream::write_block && payload.size()<=mzpico::file::stream::write_payload_bytes)) && payload[0]==1 && !payload[1] && !payload[2] && !payload[3]);
    auto session=u32(payload,4);Bytes b(payload.begin()+8,payload.end());
    if(op==1){
        require(b.empty() && (session==0 || session==generation_),session?StaleSession:BadRequest);
        Bytes info{'F','I','L','E',1,0,1,1};put32(info,generation_);put16(info,128);put16(info,128);
        put16(info,116);put16(info,1024);info.insert(info.end(),{8,2,1,1});put32(info,0xffffffff);put32(info,0x1f|mzpico::file::stream::write_capability|mzpico::file::stream::capability|(store_?(store_->writable()?0x2e0:0x80):0));
        return reply(info);
    }
    require(session==generation_,StaleSession);
    if(op==25 || op==26 || op==30)return encoded(op,b);
    if(op==31 || op==33 || op==34)return policy(op,b);
    if(op>=50 && op<=52){
        auto token=Bytes(b.begin(),b.begin()+(std::min)(b.size(),size_t(8)));
        auto& h=handle(token,1);
        if(op==50){
            require(b.size()==16 && !stream_remaining_,Full);verify(h);
            const uint32_t position=u32(b,8),length=u32(b,12);const auto size=h.file->info().size;
            require(uint64_t(position)+length<=size,Range);
            stream_handle_=token;stream_ticket_=last_id_;stream_position_=position;stream_remaining_=length;
            Bytes out{1,0};put16(out,512);put32(out,length);return reply(out);
        }
        require(token==stream_handle_ && stream_ticket_,BadHandle);
        if(op==52){
            require(b.size()==8);stream_handle_.clear();stream_ticket_=stream_position_=stream_remaining_=0;return reply();
        }
        require(b.size()==12 && stream_remaining_ && u32(b,8)==stream_position_,Order);
        verify(h);const uint16_t count=uint16_t((std::min)(stream_remaining_,uint32_t(512)));
        auto data=h.file->read(stream_position_,count);verify(h);require(data.size()==count,IoError);
        stream_position_+=count;stream_remaining_-=count;return data;
    }
    if(op>=12)return write_operation(op,b);
    if(op==2 || op==5 || op==6){
        uint32_t owner=0;auto text=name(b,op==6,owner);auto f=store_?store_->open(text,op==6):root_->open(text,op==6);
        if(op==5){auto info=f->info();Bytes out;put32(out,info.size);out.push_back(1);return reply(out);}
        auto token=allocate(std::move(f),op==6?2:1,owner);handles_[token[0]].name=text;return reply(token);
    }
    if(op==3){
        require(b.size()==14);auto& h=handle(Bytes(b.begin(),b.begin()+8),1);
        auto offset=u32(b,8);auto count=u16(b,12);require(count>=1 && count<=116 && offset<=0xffffffffu-count,Range);
        verify(h);auto size=h.file->info().size;auto data=h.file->read(offset,count);verify(h);
        require(data.size()<=count && (!data.empty() || offset>=size),IoError);
        return reply(data,offset+uint32_t(data.size()),uint64_t(offset)+data.size()>=size);
    }
    if(op==4 || op==8){auto& h=handle(b,op==4?1:2);close_handle(h);return reply();}
    if(op==9){
        require(b.size()==4);auto owner=u32(b,0);require(owner!=0,BadOwner);uint8_t count=0;
        if(store_)store_->abort_owner(owner,scope_);
        for(auto& h:handles_)if(h.file && h.owner==owner){close_handle(h);++count;}
        if(stage_owner_==owner){stage_owner_=0;stage_total_=0;stage_.clear();}
        if(target_owner_==owner){target_owner_=0;target_stage_.clear();}
        if(type_source_owner_==owner){type_source_owner_=0;type_source_.clear();}
        if(type_dest_owner_==owner){type_dest_owner_=0;type_dest_.clear();}return reply(Bytes{count});
    }
    if(op==10){
        require(b.size()==6);auto owner=u32(b,0);auto total=u16(b,4);require(owner!=0,BadOwner);
        require(total<=1024 && stage_owner_==0,stage_owner_?Full:Range);
        stage_owner_=owner;stage_total_=total;stage_.clear();return reply();
    }
    if(op==11){
        require(b.size()>=6 && stage_owner_ && stage_owner_==u32(b,0) && u16(b,4)==stage_.size());
        require(b.size()>6 && stage_.size()+b.size()-6<=stage_total_,Range);
        stage_.insert(stage_.end(),b.begin()+6,b.end());return reply({},uint32_t(stage_.size()));
    }
    if(op==7){
        require(b.size()==12);auto& h=handle(Bytes(b.begin(),b.begin()+8),2);auto offset=u16(b,8),count=u16(b,10);
        require(count>=1 && count<=116,Range);if(offset==65535){h.record.clear();offset=0;}
        if(h.record.empty()){
            require(offset==0,Range);Entry e;
            while(true){
                if(!h.file->next(e))return reply({},0,true);
                path(e.name);
                if(!h.cp932)break;
                std::string text(e.name.begin(),e.name.end());
#ifdef _WIN32
                const bool insensitive=true;
#else
                const bool insensitive=false;
#endif
                if(!wildcard(h.pattern,text,insensitive))continue;
                e.name=cp932_encode(text);break;
            }
            require(e.name.size()<=65526,Range);
            put16(h.record,uint16_t(9+e.name.size()));h.record.push_back(e.info.kind);put32(h.record,e.info.size);
            put16(h.record,uint16_t(e.name.size()));h.record.insert(h.record.end(),e.name.begin(),e.name.end());
        }
        require(offset<h.record.size(),Range);size_t end=std::min(h.record.size(),size_t(offset)+count);
        return reply(Bytes(h.record.begin()+offset,h.record.begin()+end),uint32_t(end));
    }
    throw Error(NotSupported);
}
Bytes Session::process(const Bytes& frame){
    // Caller checks private framing; echo the original outer header exactly.
    require(frame.size()>=20 && (frame.size()<=140 || (u16(frame,10)==mzpico::file::stream::write_block && frame.size()<=mzpico::file::stream::write_frame_bytes)));
    Bytes result;uint16_t status=Ok;
    try{
        diagnostic_stage_="header";
        auto epoch=u32(frame,0),id=u32(frame,4);
        require(epoch && id && u16(frame,8)==0x4649);
        if(!epoch_)epoch_=epoch;
        diagnostic_stage_="epoch_id";
        require(epoch==epoch_,StaleSession);
        const auto op=u16(frame,10);
        if(op==51 || op==52){require(stream_ticket_ && id==stream_ticket_,BadRequest);}
        else {require(id>last_id_);last_id_=id;}
        diagnostic_stage_="root.before";
        diagnostic_stage_="operation";
        require(root_!=nullptr,NotFound);
        result=execute(u16(frame,10),Bytes(frame.begin()+12,frame.end()));
        diagnostic_stage_="root.after";
        diagnostic_stage_="complete";
    }catch(const Error& e){status=e.status;result=reply();}
    Bytes out(frame.begin(),frame.begin()+12);put16(out,status);out.insert(out.end(),result.begin(),result.end());return out;
}
}
