#ifndef MZ2500_NATIVE_TRANSACTION_H
#define MZ2500_NATIVE_TRANSACTION_H
#include "storage.h"
#include <functional>

namespace mzfile {
class Transactions {
    Root& root_;
    bool writable_,poisoned_=false;
    Writer io_;
    std::function<void(const std::string&)> phase_;
    Json& records();
    Json& get(const std::string& token);
    void validate();
    void sync();
    void require_write();
    void fail(const std::string& token,uint16_t status);
    void recover();
    void validate_mutation(const Json& record);
    void recover_mutation(const std::string& token);
    void finish_mutation(const std::string& token);
public:
    Transactions(Root& root,bool writable,std::function<void(const std::string&)> phase={});
    std::string reserve(uint32_t owner,const std::string& scope);
    void begin(const std::string& token,uint32_t owner,const std::string& scope,
               uint32_t expected,const Bytes& metadata,const std::string& target,bool stream=false);
    uint32_t write(const std::string& token,uint32_t offset,const Bytes& data,bool stream=false,bool bulk=false);
    void commit(const std::string& token,uint32_t crc,bool stream=false);
    std::string stream_open(uint32_t owner,const std::string& scope,const std::string& target);
    void stream_finish(const std::string& token,uint32_t total,uint32_t crc);
    void abort(const std::string& token);
    void release(const std::string& token);
    void expire();
    bool writable()const{return writable_;}
    bool busy()const{return !io_.data.at("records").object.empty();}
    void abort_owner(uint32_t owner,const std::string& scope);
    void directory(const std::string& name,bool remove);
    void recover_one(const std::string& token);
    void mutate(const std::string& token,uint32_t owner,const std::string& scope,
                const std::string& source,const std::string* target);
    Bytes list(uint8_t index,uint16_t offset,uint32_t& position);
    std::unique_ptr<File> open(const std::string& name,bool directory);
    Bytes snapshot(const std::string& token);
    Bytes metadata(File& opened,const std::string& name,std::vector<uint64_t>* cached=nullptr);
};
}
#endif
