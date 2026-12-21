#include "../stream_protocol.h"
#include "file_host.h"
#include "text.h"
#include "transaction.h"
#include <algorithm>

namespace mzfile {
static std::string token_key(const Bytes& bytes){
    require(bytes.size()==16 && std::any_of(bytes.begin(),bytes.end(),[](uint8_t c){return c!=0;}));return hex(bytes);
}
static std::string encoded_text(const Bytes& body,uint32_t& owner,bool nonempty=false){
    require(body.size()>=6);owner=u32(body,0);require(owner!=0,BadOwner);auto len=u16(body,4);
    require(len<=114 && (!nonempty || len>0) && body.size()==6u+len);return cp932_decode(Bytes(body.begin()+6,body.end()));
}
Bytes Session::encoded(uint16_t op,const Bytes& body){
    uint32_t owner=0;auto text=encoded_text(body,owner);Bytes raw(text.begin(),text.end());require(raw.size()<=1024,NameError);
    if(op==25 || op==26){
        path(raw,true);
        if(op==25){stage_owner_=owner;stage_total_=uint16_t(raw.size());stage_=raw;target_owner_=0;target_stage_.clear();}
        else {target_owner_=owner;target_stage_=raw;}
        return reply({},uint32_t(raw.size()));
    }
    if(!text.empty() && text.back()=='/')text.pop_back();
    auto slash=text.rfind('/');std::string directory,pattern;
    bool has_wildcard=text.find_first_of("*?")!=std::string::npos;
    if(!has_wildcard){directory=text;pattern="*";}
    else if(slash==std::string::npos)pattern=text;
    else {directory=text.substr(0,slash);pattern=text.substr(slash+1);if(pattern.empty())pattern="*";
        if(pattern.find_first_of("*?")==std::string::npos){directory=text;pattern="*";}}
    require(directory.find_first_of("*?")==std::string::npos,NameError);auto relative=path(Bytes(directory.begin(),directory.end()),true);
    auto opened=store_?store_->open(relative,true):root_->open(relative,true);auto token=allocate(std::move(opened),2,owner);
    auto& h=handles_[token[0]];h.cp932=true;h.pattern=pattern;h.name=relative;return reply(token);
}
Bytes Session::policy(uint16_t op,const Bytes& b){
    if(op==33 || op==34){uint32_t owner=0;auto text=encoded_text(b,owner,true);
        for(auto c:text_points(text))require(c>=32 && c!=127,NameError);
        if(op==33){type_source_=text;type_source_owner_=owner;type_dest_.clear();type_dest_owner_=0;}
        else {type_dest_=text;type_dest_owner_=owner;}return reply();
    }
    require(b.size()==28);auto owner=u32(b,0);require(owner!=0,BadOwner);auto flags=b[4],explicit_kind=b[5];auto offset=u16(b,6);
    require(!(flags&~7) && (flags&3) && explicit_kind<=4 && (offset==0 || offset==98));
    require(type_source_owner_==owner && type_dest_owner_==owner,BadOwner);Bytes m(b.begin()+8,b.begin()+24);auto size=u32(m,8);validate_metadata(m,size);
    auto kind=explicit_kind?explicit_kind:m[1]?m[1]:(flags&1)?suffix_kind(type_source_):0;
    auto load=u16(m,4),entry=u16(m,6);if(explicit_kind){load=u16(b,24);entry=u16(b,26);}if(!kind)load=entry=0;
    std::string name=type_dest_;const std::string suffixes[]={"", ".OBJ", ".BTX", ".BSD", ".BRD"};
    if(flags&2){if(kind){const auto& suffix=suffixes[kind];
        if(explicit_kind || ((flags&4) && suffix_kind(name)!=kind))name+=suffix;}}
    else if(flags&4){auto split=name.rfind('/');if(split==std::string::npos)split=name.rfind(':');
        auto start=split==std::string::npos?0:split+1;auto leaf=name.substr(start);auto detected=suffix_kind(leaf);
        auto selected=kind?kind:detected;if(detected && detected==selected){require(leaf.size()>4,NameError);name.resize(name.size()-4);}}
    auto encoded=cp932_encode(name);require(!encoded.empty() && encoded.size()<=114,NameError);
    if(!(flags&2)){auto leaf=name.substr(name.rfind('/')==std::string::npos?0:name.rfind('/')+1);leaf=leaf.substr(leaf.rfind(':')==std::string::npos?0:leaf.rfind(':')+1);
        require(!leaf.empty() && cp932_encode(leaf).size()<=17,NameError);}
    if(kind==4)require(size%32==0 && size/32<=65535,Range);else if(kind)require(size<=65535,Range);
    require(offset<=encoded.size(),Range);m[1]=uint8_t(kind);m[4]=uint8_t(load);m[5]=uint8_t(load>>8);m[6]=uint8_t(entry);m[7]=uint8_t(entry>>8);
    put16(m,uint16_t(encoded.size()));auto end=std::min(encoded.size(),size_t(offset)+98);m.insert(m.end(),encoded.begin()+offset,encoded.begin()+end);return reply(m);
}
Bytes Session::write_operation(uint16_t op,const Bytes& b){
    // META_INFO is a read operation. Unmanaged roots have no saved MZ attributes,
    // but still provide the size so TYPE_POLICY can infer an explicit suffix.
    if(op==20){auto& h=handle(b,1);
        if(store_)return reply(store_->metadata(*h.file,h.name,&h.verified_stamp));
        Bytes out{1,0,0,0,1,0,0,0,0,0,0,0};put32(out,h.file->info().size);put32(out,0);return reply(out);}
    require(store_!=nullptr,NotSupported);
    if(op==27){require(b.size()==3);uint32_t position=0;auto out=store_->list(b[0],u16(b,1),position);return reply(out,position);}
    if(op==16 || op==28){auto key=token_key(b);if(op==28)store_->recover_one(key);auto snapshot=store_->snapshot(key);return reply(snapshot,u32(snapshot,20));}
    require(store_->writable(),NotWritable);store_->expire();
    if(op==40){uint32_t owner=0;auto text=encoded_text(b,owner,true);
        auto target=path(Bytes(text.begin(),text.end()));return reply(unhex(store_->stream_open(owner,scope_,target)));}
    if(op==mzpico::file::stream::write_block){require(b.size()>=23);auto key=token_key(Bytes(b.begin(),b.begin()+16));auto n=u16(b,20);
        require(n>=1 && n<=mzpico::file::stream::write_bytes && b.size()==22u+n);return reply({},store_->write(key,u32(b,16),Bytes(b.begin()+22,b.end()),true,true));}
    if(op==41){require(b.size()>=23);auto key=token_key(Bytes(b.begin(),b.begin()+16));auto n=u16(b,20);
        require(n>=1 && n<=98 && b.size()==22u+n);return reply({},store_->write(key,u32(b,16),Bytes(b.begin()+22,b.end()),true));}
    if(op==42){require(b.size()==24);auto key=token_key(Bytes(b.begin(),b.begin()+16));store_->stream_finish(key,u32(b,16),u32(b,20));
        auto snapshot=store_->snapshot(key);return reply(snapshot,u32(snapshot,20));}
    if(op==19){require(b.empty());Bytes out{'F','W','R','T'};put16(out,1);put16(out,1);put32(out,7);put16(out,98);put16(out,8);
        put32(out,300);put32(out,0);put32(out,0xffffffffu);put32(out,0);return reply(out);}
    if(op==21 || op==22){uint32_t owner=0;auto text=name(b,false,owner);store_->directory(text,op==22);return reply();}
    if(op==12){require(b.size()==4);auto owner=u32(b,0);require(owner!=0,BadOwner);return reply(unhex(store_->reserve(owner,scope_)));}
    if(op==23 || op==24){
        require(b.size()>=22);auto key=token_key(Bytes(b.begin(),b.begin()+16));auto owner=u32(b,16);auto src_length=u16(b,20);std::string source,destination;
        if(op==23){Bytes body;put32(body,owner);put16(body,src_length);body.insert(body.end(),b.begin()+22,b.end());source=name(body,false,owner);}
        else {require(b.size()>=24);auto dst_length=u16(b,22);
            if(src_length==65535 && dst_length==65535){require(b.size()==24);Bytes body;put32(body,owner);put16(body,65535);source=name(body,false,owner);
                require(target_owner_==owner);destination=std::string(target_stage_.begin(),target_stage_.end());target_owner_=0;target_stage_.clear();}
            else {require(b.size()==24u+src_length+dst_length);source=std::string(b.begin()+24,b.begin()+24+src_length);destination=std::string(b.begin()+24+src_length,b.end());}
        }
        store_->mutate(key,owner,scope_,source,op==24?&destination:nullptr);auto snapshot=store_->snapshot(key);return reply(snapshot);
    }
    require(op>=13 && op<=18,NotSupported);require(b.size()>=16);auto key=token_key(Bytes(b.begin(),b.begin()+16));
    if(op==13){require(b.size()>=44);auto owner=u32(b,16),expected=u32(b,20);require(u16(b,24)==0);Bytes m(b.begin()+26,b.begin()+42);validate_metadata(m,expected);
        auto n=u16(b,42);Bytes raw;
        if(n==65535){require(b.size()==44 && stage_owner_==owner && stage_.size()==stage_total_);raw=stage_;}
        else {require(n>=1 && n<=76 && b.size()==44u+n);raw=Bytes(b.begin()+44,b.end());}
        auto text=path(raw);store_->begin(key,owner,scope_,expected,m,text);if(n==65535){stage_owner_=0;stage_.clear();}return reply();
    }
    if(op==14){require(b.size()>=23);auto n=u16(b,20);require(n>=1 && n<=98 && b.size()==22u+n);
        return reply({},store_->write(key,u32(b,16),Bytes(b.begin()+22,b.end())));}
    if(op==15){require(b.size()==20);store_->commit(key,u32(b,16));}
    else {require(b.size()==16);if(op==17)store_->abort(key);if(op==18){store_->release(key);return reply();}}
    auto snapshot=store_->snapshot(key);return reply(snapshot,u32(snapshot,20));
}
}
