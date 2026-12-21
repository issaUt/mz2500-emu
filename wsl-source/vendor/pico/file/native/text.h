#ifndef MZ2500_NATIVE_TEXT_H
#define MZ2500_NATIVE_TEXT_H
#include "file_host.h"
namespace mzfile {
std::vector<uint32_t> text_points(const std::string& text);
std::string text_utf8(uint32_t point);
std::string casefold(const std::string& text);
std::string cp932_decode(const Bytes& bytes);
Bytes cp932_encode(const std::string& text,bool backslash_replace=false);
bool wildcard(const std::string& pattern,const std::string& name,bool insensitive);
uint8_t suffix_kind(const std::string& name);
void validate_metadata(const Bytes& bytes,uint32_t expected);
}
#endif
