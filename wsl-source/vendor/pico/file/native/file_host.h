#ifndef MZ2500_NATIVE_FILE_HOST_H
#define MZ2500_NATIVE_FILE_HOST_H
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace mzfile {
using Bytes=std::vector<uint8_t>;
enum Status : uint16_t {Ok=0,BadRequest=1,StaleSession=2,BadOwner=3,BadHandle=4,
    NotFound=5,Denied=6,Full=7,Range=8,NotSupported=9,NameError=10,IoError=11,
    Exists=12,Order=13,Incomplete=14,Uncertain=15,RecoveryRequired=16,
    MetadataError=17,NotWritable=18,BadToken=19,Conflict=20,NotEmpty=21};
struct Error {uint16_t status; explicit Error(uint16_t value):status(value){}};
inline void require(bool condition,uint16_t status=BadRequest){if(!condition)throw Error(status);}
uint16_t u16(const Bytes& b,size_t p);
uint32_t u32(const Bytes& b,size_t p);
void put16(Bytes& b,uint16_t n);
void put32(Bytes& b,uint32_t n);
std::string path(const Bytes& raw,bool allow_root=false);
bool internal(const std::string& text);
uint32_t random32();
struct Info {uint32_t size; uint8_t kind;};
struct Entry {Bytes name;Info info;};

class File {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit File(std::unique_ptr<Impl> impl);
    friend class Root;
    friend class Writer;
    friend class RootLock;
public:
    ~File();
    Info info();
    Bytes read(uint32_t offset,uint16_t count);
    bool next(Entry& entry);
    std::vector<uint64_t> identity();
    std::vector<uint64_t> stamp();
    void write(uint32_t offset,const Bytes& data);
    void flush();
    void truncate(uint32_t size);
};
class Root {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    explicit Root(const std::string& absolute);
    ~Root();
    std::unique_ptr<File> open(const std::string& relative,bool directory);
    std::string absolute();
    void unmanaged();
};

class Transactions;
class Session {
    struct Handle {
        std::unique_ptr<File> file;
        uint32_t owner=0;
        uint8_t kind=0;
        uint16_t generation=0;
        Bytes record;
        std::string name,pattern;
        bool cp932=false;
        std::vector<uint64_t> verified_stamp;
    };
    Root* root_;
    Transactions* store_;
    std::string scope_;
    Handle handles_[10];
    uint32_t generation_,epoch_=0,last_id_=0,stage_owner_=0;
    uint16_t stage_total_=0;
    Bytes stage_;
    Bytes target_stage_;
    uint32_t target_owner_=0,type_source_owner_=0,type_dest_owner_=0;
    Bytes stream_handle_;
    uint32_t stream_ticket_=0,stream_position_=0,stream_remaining_=0;
    const char* diagnostic_stage_="none";
    std::string type_source_,type_dest_;
    Bytes reply(const Bytes& body={},uint32_t position=0,bool eof=false)const;
    Bytes execute(uint16_t op,const Bytes& payload);
    Bytes encoded(uint16_t op,const Bytes& body);
    Bytes policy(uint16_t op,const Bytes& body);
    Bytes write_operation(uint16_t op,const Bytes& body);
    void verify(Handle& handle);
    void close_handle(Handle& handle);
    Handle& handle(const Bytes& token,uint8_t kind);
    Bytes allocate(std::unique_ptr<File> file,uint8_t kind,uint32_t owner);
    std::string name(const Bytes& body,bool directory,uint32_t& owner);
public:
    const char* diagnostic_stage()const{return diagnostic_stage_;}
    explicit Session(Root& root,Transactions* store=nullptr);
    explicit Session(Root* root,Transactions* store=nullptr);
    bool busy()const;
    void rebind(Root* root,Transactions* store)noexcept;
    Bytes process(const Bytes& frame);
};
}
#endif
