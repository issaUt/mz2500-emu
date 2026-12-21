#ifndef MZ2500_NATIVE_JOURNAL_H
#define MZ2500_NATIVE_JOURNAL_H
#include "file_host.h"
#include <map>

namespace mzfile {
// Number spelling is retained so 64-bit file identities never pass through double.
class Json {
public:
    enum Type {Null, Boolean, Number, String, Array, Object};
    Type type=Null;
    std::string text;
    std::vector<Json> array;
    std::map<std::string,Json> object;
    Json()=default;
    explicit Json(Type t):type(t){}
    explicit Json(const std::string& s):type(String),text(s){}
    static Json number(uint64_t n);
    static Json boolean(bool b);
    uint64_t integer()const;
    bool boolean()const;
    const std::string& string()const;
    const Json& at(const std::string& key)const;
    Json& at(const std::string& key);
    Json& operator[](const std::string& key);
    bool contains(const std::string& key)const;
};
Json parse_json(const Bytes& raw);
Bytes encode_json(const Json& value);
std::string hex(const Bytes& data);
Bytes unhex(const std::string& text);
uint32_t crc32(const Bytes& data,uint32_t previous=0);
class Sha256 {
    uint32_t state_[8];
    uint8_t block_[64]{};
    uint64_t size_=0;
    size_t used_=0;
    void compress();
public:
    Sha256();
    void update(const Bytes& data);
    std::string finish();
};
}
#endif
