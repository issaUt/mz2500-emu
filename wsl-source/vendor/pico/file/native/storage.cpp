#include "storage.h"
#include <algorithm>

namespace mzfile {
std::string random_key(){Bytes result;for(int i=0;i<4;++i)put32(result,random32());return hex(result);}
static void key_name(const std::string& key){
    require(key.size()==32,BadToken);auto b=unhex(key);
    require(std::any_of(b.begin(),b.end(),[](uint8_t c){return c!=0;}),BadToken);
    require(hex(b)==key,BadToken);
}
Digest digest(File& f,uint32_t limit){
    Sha256 sha;uint32_t crc=0,offset=0;
    while(offset<limit){auto data=f.read(offset,uint16_t(std::min<uint32_t>(65535,limit-offset)));
        if(data.empty())break;
        sha.update(data);crc=crc32(data,crc);offset+=uint32_t(data.size());}
    return Digest{offset,sha.finish(),crc};
}
Writer::Writer(Root& root,bool writable):root_(root),writable_(writable){
    anchor_=root_.open(".",true);
    if(writable_)root_lock_.reset(new RootLock(*anchor_));
    data=Json(Json::Object);data["version"]=Json::number(2);data["records"]=Json(Json::Object);
    Json ids(Json::Array);for(auto id:anchor_->identity())ids.array.push_back(Json::number(id));data["root_identity"]=ids;
    try{root_.open(".mz2500-file-root",false);legacy_=true;}
    catch(const Error& e){if(e.status!=NotFound)throw;}
    // Legacy metadata is never migrated or deleted implicitly.
    require(!legacy_ || !writable_,RecoveryRequired);
    try{directory_=relative(*anchor_,".mz2500-file",true,false,false);}
    catch(const Error& e){if(e.status!=NotFound || legacy_)throw;return;}
    directory_id_=directory_->identity();
    std::unique_ptr<File> manifest;
    try{manifest=relative(*directory_,"manifest.json",false,false,false);}
    catch(const Error& e){
        if(e.status!=NotFound || legacy_)throw;
        discard_manifest_temps(true);return;
    }
    auto length=manifest->info().size;require(length<=4194304,RecoveryRequired);Bytes bytes;
    while(bytes.size()<length){auto part=manifest->read(uint32_t(bytes.size()),uint16_t(std::min<size_t>(65535,length-bytes.size())));
        require(!part.empty(),RecoveryRequired);bytes.insert(bytes.end(),part.begin(),part.end());}
    auto loaded=parse_json(bytes);require(loaded.at("records").type==Json::Object,RecoveryRequired);
    if(legacy_){require(loaded.at("version").integer()==1 && loaded.at("records").object.empty(),RecoveryRequired);return;}
    require(loaded.at("version").integer()==2 && encode_json(loaded.at("root_identity"))==encode_json(ids),RecoveryRequired);
    require(!loaded.contains("files"),RecoveryRequired);data=loaded;
    if(writable_)discard_manifest_temps();
}
Writer::~Writer()=default;
void Writer::discard_manifest_temps(bool only_temps){
    auto scan=relative(*anchor_,".mz2500-file",true,false,false);Entry entry;std::vector<std::string> names;
    while(scan->next(entry)){
        auto name=std::string(entry.name.begin(),entry.name.end());bool temp=false;
        if(entry.info.kind==1 && name.size()==45 && name.compare(0,9,"manifest-")==0 && name.compare(41,4,".tmp")==0){
            try{key_name(name.substr(9,32));temp=true;}catch(const Error&){}
        }
        require(temp || !only_temps,RecoveryRequired);if(temp)names.push_back(name);
    }
    scan.reset();if(writable_)for(const auto& name:names)remove(*directory_,name);
}
void Writer::ensure_directory(){
    require(!legacy_,RecoveryRequired);
    try{root_.open(".mz2500-file-root",false);throw Error(RecoveryRequired);}
    catch(const Error& e){if(e.status!=NotFound)throw;}
    if(!directory_){mkdir(*anchor_,".mz2500-file");directory_=relative(*anchor_,".mz2500-file",true,false,false);directory_id_=directory_->identity();}
    auto live=root_.open(".mz2500-file",true);require(live->identity()==directory_id_,RecoveryRequired);
}
void Writer::idle(){
    if(!directory_)return;
    auto live=root_.open(".mz2500-file",true);require(live->identity()==directory_id_,RecoveryRequired);live.reset();
    auto scan=relative(*anchor_,".mz2500-file",true,false,false);Entry entry;
    while(scan->next(entry))require(entry.info.kind==1 && std::string(entry.name.begin(),entry.name.end())=="manifest.json",RecoveryRequired);
    scan.reset();remove(*directory_,"manifest.json");erase_directory();directory_.reset();directory_id_.clear();
}
void Writer::save(){
    require(writable_,NotWritable);require(!legacy_,RecoveryRequired);
    if(data.at("records").object.empty()){idle();return;}
    ensure_directory();auto name="manifest-"+random_key()+".tmp";
    auto f=relative(*directory_,name,false,true,true,true);
    f->write(0,encode_json(data));f->flush();f.reset();
    rename(*directory_,name,*directory_,"manifest.json",true);
}
std::unique_ptr<File> Writer::temporary(const std::string& key,bool create){
    require(writable_,NotWritable);key_name(key);if(create)ensure_directory();else require(directory_!=nullptr,NotFound);
    return relative(*directory_,key+".data",false,create,true,true);
}
void Writer::cleanup(const std::string& key){require(writable_,NotWritable);key_name(key);if(directory_)remove(*directory_,key+".data");}
void Writer::publish(const std::string& key,const std::string& target,bool& renamed){
    require(writable_,NotWritable);key_name(key);path(Bytes(target.begin(),target.end()));
    auto slash=target.rfind('/');require(slash==std::string::npos || nested(),NotSupported);
    auto parent=root_.open(slash==std::string::npos?".":target.substr(0,slash),true);guard(*parent);
    rename(*directory_,key+".data",*parent,slash==std::string::npos?target:target.substr(slash+1),false,&renamed);
}
void Writer::validate_target(const std::string& target){
    path(Bytes(target.begin(),target.end()));auto slash=target.rfind('/');
    auto parent=root_.open(slash==std::string::npos?".":target.substr(0,slash),true);guard(*parent);
}
std::string Writer::mutation_probe(const std::string& target,bool removed,const std::string& key,const Json& record){
    std::unique_ptr<File> f;
    try{
        if(removed){key_name(key);f=relative(*directory_,key+".removed",false,false,false);}
        else {path(Bytes(target.begin(),target.end()));f=root_.open(target,record.at("action").string()=="rename_dir");guard(*f);}
    }catch(const Error& e){if(e.status==NotFound)return "missing";throw;}
    auto ids=f->identity();const auto& expected=record.at("identity");require(expected.type==Json::Array && expected.array.size()==2,RecoveryRequired);
    if(record.at("action").string()=="rename_dir")
        return expected.array[0].integer()==ids[0] && expected.array[1].integer()==ids[1]?"match":"other";
    auto before=f->stamp();auto actual=digest(*f);
    return expected.array[0].integer()==ids[0] && expected.array[1].integer()==ids[1] &&
        record.at("size").integer()==actual.size && record.at("sha256").string()==actual.sha && before==f->stamp()?"match":"other";
}
}
