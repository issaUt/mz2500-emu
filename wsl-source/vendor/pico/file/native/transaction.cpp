#include "../stream_protocol.h"
#include "transaction.h"
#include "text.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>

namespace mzfile {
static uint32_t number(const Json& r,const std::string& key){auto n=r.at(key).integer();require(n<=0xffffffffu,RecoveryRequired);return uint32_t(n);}
static bool terminal(uint32_t s){return s>=4 && s<=6;}
static bool streaming(const Json& r){return r.contains("stream") && r.at("stream").boolean();}
static Json identity(const std::vector<uint64_t>& ids){Json j(Json::Array);for(auto n:ids)j.array.push_back(Json::number(n));return j;}
static bool same_identity(const Json& j,const std::vector<uint64_t>& ids){
    require(j.type==Json::Array && j.array.size()==2,RecoveryRequired);
    return j.array[0].integer()==ids[0] && j.array[1].integer()==ids[1];
}
static std::string validate_key(const std::string& token){
    auto b=unhex(token);require(b.size()==16 && std::any_of(b.begin(),b.end(),[](uint8_t c){return c!=0;}));
    require(hex(b)==token);return token;
}
static std::string target_name(const std::string& target){
    auto name=path(Bytes(target.begin(),target.end()));
#ifdef _WIN32
    name=casefold(name);
#endif
    return name;
}
static double expires(const Json& r){
    const auto& j=r.at("expires");require(j.type==Json::Number,RecoveryRequired);char* end=nullptr;
    auto t=std::strtod(j.text.c_str(),&end);require(end==j.text.c_str()+j.text.size() && std::isfinite(t) && t>=0,RecoveryRequired);return t;
}
Json& Transactions::records(){return io_.data.at("records");}
Json& Transactions::get(const std::string& token){validate_key(token);auto i=records().object.find(token);require(i!=records().object.end(),BadToken);return i->second;}
Transactions::Transactions(Root& root,bool writable,std::function<void(const std::string&)> phase):
    root_(root),writable_(writable),io_(root,writable),phase_(phase?phase:[](const std::string&){}){
    validate();if(writable_)recover();
}
void Transactions::validate(){
    require(records().object.size()<=8,RecoveryRequired);
    for(const auto& pair:records().object){validate_key(pair.first);const auto& r=pair.second;
        if(r.contains("action")){validate_mutation(r);continue;}
        auto s=number(r,"state");require(s>=1 && s<=7 && number(r,"accepted")<=number(r,"expected"),RecoveryRequired);
        if(r.contains("stream")){
            require(streaming(r) && r.contains("sealed"),RecoveryRequired);
            const bool sealed=r.at("sealed").boolean();
            require(sealed || number(r,"expected")==0xffffffffu,RecoveryRequired);
            require((s!=3 && s!=4) || sealed,RecoveryRequired);
        }else require(!r.contains("sealed"),RecoveryRequired);
        require(number(r,"owner")!=0,RecoveryRequired);r.at("scope").string();r.at("published").boolean();r.at("cleanup").boolean();
        require(number(r,"status")<=21,RecoveryRequired);
        if(s==1)expires(r);
        if(r.contains("path")){
            auto raw=unhex(r.at("path").string());auto target=path(raw);
            require(r.at("path_name").string()==target_name(target),RecoveryRequired);
        }else require(s==1 || s==5 || s==6,RecoveryRequired);
        if(r.contains("identity"))same_identity(r.at("identity"),{0,0});
        if(s==3 || s==4 || (s==7 && r.contains("sha256")))
            require(unhex(r.at("sha256").string()).size()==32 && r.contains("identity"),RecoveryRequired);
    }
}
void Transactions::sync(){
    require(!poisoned_,IoError);try{io_.save();}catch(...){poisoned_=true;throw;}
}
void Transactions::require_write(){require(writable_,NotWritable);require(!poisoned_,RecoveryRequired);}
void Transactions::expire(){
    if(!writable_)return;
    bool changed=false;auto& all=records().object;
    for(auto i=all.begin();i!=all.end();){if(number(i->second,"state")==1 && double(std::time(nullptr))>=expires(i->second)){
        io_.cleanup(i->first);i=all.erase(i);changed=true;}else ++i;}
    if(changed)sync();
}
void Transactions::recover(){
    std::vector<std::string> finished;
    for(auto& pair:records().object){auto& r=pair.second;auto token=pair.first;
        if(r.contains("action")){
            recover_mutation(token);
            if(terminal(number(r,"state")) && r.at("cleanup").boolean())finished.push_back(token);
            continue;
        }
        // A new registration discards interrupted writes, never published host files.
        std::unique_ptr<File> temp;
        try{temp=io_.temporary(token);}catch(const Error& e){if(e.status!=NotFound)throw;}
        if(temp && r.contains("identity"))require(same_identity(r.at("identity"),temp->identity()),RecoveryRequired);
        temp.reset();io_.cleanup(token);finished.push_back(token);
    }
    for(const auto& token:finished)records().object.erase(token);
    expire();sync();
}
std::string Transactions::reserve(uint32_t owner,const std::string& scope){
    require_write();require(owner!=0,BadOwner);expire();require(records().object.size()<8,Full);
    for(const auto& item:records().object){auto s=number(item.second,"state");require(s!=1 && s!=2 && s!=3 && s!=7,Full);}
    auto token=random_key();while(records().object.count(token))token=random_key();Json r(Json::Object);
    r["state"]=Json::number(1);r["owner"]=Json::number(owner);r["scope"]=Json(scope);
    r["accepted"]=Json::number(0);r["expected"]=Json::number(0);r["status"]=Json::number(0);
    r["published"]=Json::boolean(false);r["cleanup"]=Json::boolean(true);r["expires"]=Json::number(uint64_t(std::time(nullptr))+300);
    records()[token]=r;sync();phase_("reserved");return token;
}
void Transactions::begin(const std::string& token,uint32_t owner,const std::string& scope,uint32_t expected,
                            const Bytes& metadata,const std::string& target,bool stream){
    require_write();expire();auto& r=get(token);require(number(r,"state")==1,Order);
    require(number(r,"owner")==owner && r.at("scope").string()==scope,BadOwner);
    auto name=target_name(target);validate_metadata(metadata,expected);
    require(!stream || (expected==0xffffffffu && metadata[1]==0 && !u16(metadata,4) && !u16(metadata,6)));
    require(io_.nested() || target.find('/')==std::string::npos,NotSupported);
    try{auto existing=root_.open(target,false);throw Error(Exists);}catch(const Error& e){if(e.status!=NotFound)throw;}
    if(target.find('/')!=std::string::npos){auto parent=root_.open(target.substr(0,target.rfind('/')),true);io_.guard(*parent);}
    r["state"]=Json::number(2);r["expected"]=Json::number(expected);
    r["path"]=Json(hex(Bytes(target.begin(),target.end())));r["path_name"]=Json(name);r["crc"]=Json::number(0);r["cleanup"]=Json::boolean(false);
    if(stream){r["stream"]=Json::boolean(true);r["sealed"]=Json::boolean(false);}
    sync();phase_("begin_record");
    try{auto f=io_.temporary(token,true);r["identity"]=identity(f->identity());f.reset();sync();phase_("begin_file");}
    catch(const Error&){fail(token,IoError);throw;}
}
void Transactions::fail(const std::string& token,uint16_t status){
    auto& r=get(token);r["state"]=Json::number(6);r["status"]=Json::number(status);
    try{io_.cleanup(token);r["cleanup"]=Json::boolean(true);}catch(const Error&){r["cleanup"]=Json::boolean(false);}
    try{require(!poisoned_,IoError);sync();}catch(const Error&){r["state"]=Json::number(7);r["status"]=Json::number(Uncertain);throw Error(RecoveryRequired);}
}
uint32_t Transactions::write(const std::string& token,uint32_t offset,const Bytes& data,bool stream,bool bulk){
    require_write();auto& r=get(token);require(number(r,"state")==2 && offset==number(r,"accepted"),Order);
    require(streaming(r)==stream && (!stream || !r.at("sealed").boolean()),Order);
    require(!data.empty() && data.size()<=((bulk && stream)?mzpico::file::stream::write_bytes:98u) && uint64_t(offset)+data.size()<=number(r,"expected"),Range);
    try{auto f=io_.temporary(token);require(same_identity(r.at("identity"),f->identity()) && f->info().size==offset,Conflict);
        f->write(offset,data);phase_("write_data");f.reset();r["accepted"]=Json::number(offset+data.size());r["crc"]=Json::number(crc32(data,number(r,"crc")));
        // Interrupted transfers are discarded on session registration. Keep progress
        // in memory; persisting it for each <=98-byte packet forces an NTFS flush.
        // commit() still flushes payload and persists the prepared record before publish.
        phase_("write_accepted");
    }catch(const Error&){fail(token,IoError);throw;}
    return number(r,"accepted");
}
void Transactions::commit(const std::string& token,uint32_t crc,bool stream){
    require_write();auto& r=get(token);require(number(r,"state")==2,Order);
    require(streaming(r)==stream && (!stream || r.at("sealed").boolean()),Order);
    require(number(r,"accepted")==number(r,"expected"),Incomplete);
    if(crc!=number(r,"crc")){fail(token,Conflict);throw Error(Conflict);}Digest d{};
    try{auto f=io_.temporary(token);require(same_identity(r.at("identity"),f->identity()),Conflict);f->flush();d=digest(*f);
        require(d.size==number(r,"expected") && d.crc==crc,Conflict);
    }catch(const Error& e){fail(token,e.status);throw;}
    r["state"]=Json::number(3);r["sha256"]=Json(d.sha);
    try{sync();}catch(const Error&){r["state"]=Json::number(7);r["status"]=Json::number(Uncertain);throw Error(RecoveryRequired);}
    phase_("prepared");bool renamed=false;
    try{auto raw=unhex(r.at("path").string());io_.publish(token,std::string(raw.begin(),raw.end()),renamed);phase_("published");
        r["state"]=Json::number(4);r["status"]=Json::number(0);r["published"]=Json::boolean(true);r["cleanup"]=Json::boolean(true);
        phase_("before_receipt");sync();phase_("receipt");
    }catch(const Error& e){
        if(e.status==Exists && !renamed){fail(token,Exists);throw;}
        r["state"]=Json::number(7);r["status"]=Json::number(Uncertain);r["published"]=Json::boolean(renamed);
        if(!poisoned_)sync();
        throw Error(Uncertain);
    }
}
std::string Transactions::stream_open(uint32_t owner,const std::string& scope,const std::string& target){
    auto token=reserve(owner,scope);
    try{
        Bytes metadata{1,0,0,0,0,0,0,0};put32(metadata,0xffffffffu);put32(metadata,0);
        begin(token,owner,scope,0xffffffffu,metadata,target,true);return token;
    }catch(const Error&){
        if(!poisoned_){auto state=number(get(token),"state");
            if(state==1 || terminal(state)){try{abort(token);release(token);}catch(const Error&){throw Error(RecoveryRequired);}}
        }
        throw;
    }
}
void Transactions::stream_finish(const std::string& token,uint32_t total,uint32_t crc){
    require_write();auto& r=get(token);require(streaming(r),Order);
    if(number(r,"state")==4){require(total==number(r,"expected") && crc==number(r,"crc"),Conflict);return;}
    require(number(r,"state")==2,Order);require(total==number(r,"accepted"),Incomplete);
    if(crc!=number(r,"crc")){fail(token,Conflict);throw Error(Conflict);}
    if(!r.at("sealed").boolean()){
        r["expected"]=Json::number(total);r["sealed"]=Json::boolean(true);
        sync();phase_("stream_sealed");
    }
    require(total==number(r,"expected"),Conflict);commit(token,crc,true);
}
void Transactions::abort(const std::string& token){
    require_write();auto& r=get(token);auto state=number(r,"state");require(state!=3 && state!=7,Order);
    if(r.contains("action")){
        if(state==4 && r.at("action").string()=="remove" && !r.at("cleanup").boolean()){io_.mutation_cleanup(token,r);r["cleanup"]=Json::boolean(true);sync();}return;
    }
    if(!terminal(state)){io_.cleanup(token);r["state"]=Json::number(5);r["status"]=Json::number(0);r["cleanup"]=Json::boolean(true);sync();}
    else if(!r.at("cleanup").boolean()){io_.cleanup(token);r["cleanup"]=Json::boolean(true);sync();}
}
void Transactions::release(const std::string& token){
    require_write();const auto& r=get(token);require(terminal(number(r,"state")) && r.at("cleanup").boolean(),Order);records().object.erase(token);sync();
}
Bytes Transactions::snapshot(const std::string& token){
    validate_key(token);Bytes b=unhex(token);auto it=records().object.find(token);
    if(it==records().object.end()){b.resize(32,0);return b;}
    const auto& r=it->second;auto state=number(r,"state");b.push_back(uint8_t(state));
    // Legacy receipt discriminator, not a claim that host MZ attributes exist.
    b.push_back(r.contains("action")?0:state==3 || state==4 || (state==7 && r.contains("sha256"))?2:r.contains("path")?3:0);
    put16(b,uint16_t(1|(r.at("published").boolean()?2:0)));put32(b,number(r,"accepted"));put32(b,number(r,"expected"));put16(b,uint16_t(number(r,"status")));put16(b,0);return b;
}
std::unique_ptr<File> Transactions::open(const std::string& target,bool directory){
    auto name=directory && target=="."?target:target_name(target);
    for(const auto& pair:records().object){const auto& r=pair.second;auto s=number(r,"state");
        if(s!=3 && s!=7)continue;
        if(r.contains("action"))require(name!=r.at("src_name").string() && (!r.contains("dst_name") || name!=r.at("dst_name").string()),RecoveryRequired);
        else if(r.contains("path_name"))require(name!=r.at("path_name").string(),RecoveryRequired);
    }
    auto f=root_.open(target,directory);
    io_.guard(*f);if(!directory)metadata(*f,target);return f;
}
void Transactions::abort_owner(uint32_t owner,const std::string& scope){
    if(!writable_)return;
    std::vector<std::string> keys;
    for(const auto& pair:records().object){const auto& r=pair.second;auto s=number(r,"state");
        if(number(r,"owner")==owner && r.at("scope").string()==scope && (s==1 || s==2 || terminal(s)))keys.push_back(pair.first);}
    for(const auto& key:keys){abort(key);release(key);}
}
void Transactions::directory(const std::string& target,bool remove){
    require_write();auto name=target_name(target);
    for(const auto& item:records().object){auto s=number(item.second,"state");require(s!=1 && s!=2 && s!=3 && s!=7,Full);}
    require(name.find('/')==std::string::npos || io_.nested(),NotSupported);
    if(remove)io_.remove_directory(target);
    else io_.create_directory(target);
}
void Transactions::recover_one(const std::string& token){
    require_write();auto& r=get(token);if(r.contains("action")){recover_mutation(token);sync();return;}
    auto state=number(r,"state");if(state==1 || state==2 || terminal(state))return;
    require(state==3 || state==7,Order);auto raw=unhex(r.at("path").string());std::string name(raw.begin(),raw.end());
    std::unique_ptr<File> target,temp;
    try{target=root_.open(name,false);}catch(const Error& e){if(e.status!=NotFound)throw;}
    if(target){io_.guard(*target);auto stamp=target->stamp();auto d=digest(*target);
        if(r.contains("identity") && same_identity(r.at("identity"),target->identity()) && d.size==number(r,"expected") && r.contains("sha256") &&
            d.sha==r.at("sha256").string() && stamp==target->stamp()){
            r["state"]=Json::number(4);r["status"]=Json::number(0);r["published"]=Json::boolean(true);
            io_.cleanup(token);r["cleanup"]=Json::boolean(true);sync();return;
        }
    }
    try{temp=io_.temporary(token);}catch(const Error& e){if(e.status!=NotFound)throw;}
    if(temp && !target && r.contains("identity") && same_identity(r.at("identity"),temp->identity()) && temp->info().size>=number(r,"accepted") &&
        r.contains("crc") && digest(*temp,number(r,"accepted")).crc==number(r,"crc")){
        temp->truncate(number(r,"accepted"));
        r["state"]=Json::number(2);r["status"]=Json::number(0);r["published"]=Json::boolean(false);sync();return;
    }
    if(!target && !temp && !r.contains("identity") && !r.contains("sha256") && !number(r,"accepted")){
        r["state"]=Json::number(6);r["status"]=Json::number(Incomplete);r["published"]=Json::boolean(false);r["cleanup"]=Json::boolean(true);sync();return;
    }
    throw Error(RecoveryRequired);
}
Bytes Transactions::list(uint8_t index,uint16_t offset,uint32_t& position){
    require(index<=records().object.size(),Range);if(index==records().object.size()){position=0;return Bytes{1};}
    auto it=records().object.begin();std::advance(it,index);const auto& r=it->second;Bytes src,dst;
    if(r.contains("path") || r.contains("src")){auto raw=unhex(r.at(r.contains("src")?"src":"path").string());src=cp932_encode(std::string(raw.begin(),raw.end()),true);}
    if(r.contains("dst")){auto raw=unhex(r.at("dst").string());dst=cp932_encode(std::string(raw.begin(),raw.end()),true);}
    auto src_size=src.size();src.insert(src.end(),dst.begin(),dst.end());require(offset<=src.size(),Range);auto end=std::min(src.size(),size_t(offset)+80);position=uint32_t(end);
    Bytes b{0,index,uint8_t(end==src.size()),uint8_t(r.at("cleanup").boolean())};auto key=unhex(it->first);b.insert(b.end(),key.begin(),key.end());
    b.push_back(uint8_t(number(r,"state")));b.push_back(r.contains("action")?uint8_t(r.at("action").string()=="remove"?1:2):0);
    put32(b,number(r,"accepted"));put32(b,number(r,"expected"));put16(b,uint16_t(src_size));put16(b,uint16_t(dst.size()));
    b.insert(b.end(),src.begin()+offset,src.begin()+end);return b;
}
void Transactions::validate_mutation(const Json& r){
    auto action=r.at("action").string();auto state=number(r,"state");
    require((action=="move" || action=="rename_dir" || action=="remove") && (state==3 || state==4 || state==6 || state==7),RecoveryRequired);
    require(number(r,"accepted")==0 && number(r,"expected")==0 && unhex(r.at("sha256").string()).size()==32,RecoveryRequired);
    same_identity(r.at("identity"),{0,0});number(r,"size");number(r,"owner");r.at("scope").string();r.at("cleanup").boolean();r.at("published").boolean();
    auto src=unhex(r.at("src").string());require(target_name(std::string(src.begin(),src.end()))==r.at("src_name").string(),RecoveryRequired);
    if(action!="remove"){auto dst=unhex(r.at("dst").string());require(target_name(std::string(dst.begin(),dst.end()))==r.at("dst_name").string(),RecoveryRequired);}
}
void Transactions::mutate(const std::string& token,uint32_t owner,const std::string& scope,const std::string& source,const std::string* destination){
    require_write();auto& r=get(token);require(number(r,"state")==1,Order);require(number(r,"owner")==owner && r.at("scope").string()==scope,BadOwner);
    require(io_.mutations(),NotSupported);auto src=target_name(source);auto dst=destination?target_name(*destination):std::string();require(!destination || src!=dst,Exists);
    if(destination){io_.validate_target(*destination);
        try{root_.open(*destination,false);throw Error(Exists);}catch(const Error& e){if(e.status!=NotFound)throw;}}
    std::unique_ptr<File> opened;
    bool directory=false;
    try { opened=open(source,false); }
    catch(const Error& original){
        if(!destination)throw;
        try { opened=open(source,true); } catch(const Error&) { throw original; }
        directory=true;
        require(source.substr(0,source.rfind('/')+1)==destination->substr(0,destination->rfind('/')+1),Denied);
        // Keep pending file transactions from losing their parent.
        for(const auto& item:records().object){
            if(item.first==token)continue;
            auto state=number(item.second,"state");
            require(state!=1 && state!=2 && state!=3 && state!=7,Full);
        }
    }
    auto before=opened->stamp();
    // Directory recovery checks identity, not a digest of mutable children.
    auto d=directory?Digest{0,Sha256().finish(),0}:digest(*opened);
    require(before==opened->stamp(),Conflict);auto ids=opened->identity();
    opened.reset();
    r["action"]=Json(directory?"rename_dir":destination?"move":"remove");r["src"]=Json(hex(Bytes(source.begin(),source.end())));r["src_name"]=Json(src);
    r["identity"]=identity(ids);r["size"]=Json::number(d.size);r["sha256"]=Json(d.sha);r["state"]=Json::number(3);r["cleanup"]=Json::boolean(false);
    if(destination){r["dst"]=Json(hex(Bytes(destination->begin(),destination->end())));r["dst_name"]=Json(dst);}
    try{sync();}catch(const Error&){r["state"]=Json::number(7);r["status"]=Json::number(Uncertain);throw Error(Uncertain);}
    phase_("mutation_prepared");bool applied=false;
    try{io_.mutation_apply(token,r,applied);phase_("mutation_applied");finish_mutation(token);}
    catch(const Error&){r["state"]=Json::number(7);r["status"]=Json::number(Uncertain);r["published"]=Json::boolean(applied);if(!poisoned_)sync();throw Error(Uncertain);}
}
void Transactions::finish_mutation(const std::string& token){
    auto& r=get(token);
    bool move=r.at("action").string()!="remove";
    r["state"]=Json::number(4);r["status"]=Json::number(0);r["published"]=Json::boolean(true);r["cleanup"]=Json::boolean(move);
    phase_("mutation_before_receipt");sync();phase_("mutation_receipt");
    if(!move){io_.mutation_cleanup(token,r);r["cleanup"]=Json::boolean(true);sync();phase_("mutation_cleanup");}
}
void Transactions::recover_mutation(const std::string& token){
    auto& r=get(token);auto state=number(r,"state");if(state==6)return;
    try{
        bool move=r.at("action").string()!="remove";
        if(state==4){if(!move && !r.at("cleanup").boolean()){io_.mutation_cleanup(token,r);r["cleanup"]=Json::boolean(true);}return;}
        auto raw=unhex(r.at("src").string());auto source=io_.mutation_probe(std::string(raw.begin(),raw.end()),false,token,r);std::string dst;
        if(move){auto b=unhex(r.at("dst").string());dst=std::string(b.begin(),b.end());}
        auto target=io_.mutation_probe(dst,!move,token,r);
        if(target=="match" && source!="match"){finish_mutation(token);return;}
        if(source=="match" && (target=="missing" || (target=="other" && move))){
            r["state"]=Json::number(6);r["status"]=Json::number(Conflict);r["published"]=Json::boolean(false);r["cleanup"]=Json::boolean(true);return;
        }
        r["state"]=Json::number(7);r["status"]=Json::number(Uncertain);
    }catch(const Error&){r["state"]=Json::number(7);r["status"]=Json::number(Uncertain);}
}
Bytes Transactions::metadata(File& opened,const std::string& target,std::vector<uint64_t>* cached){
    target_name(target);io_.guard(opened);
    if(cached){auto stamp=opened.stamp();require(cached->empty() || *cached==stamp,Conflict);*cached=stamp;}
    Bytes out{1,0,0,0,1,0,0,0,0,0,0,0};put32(out,opened.info().size);put32(out,0);return out;
}
}
