#ifndef MZ2500_FILE_STREAM_PROTOCOL_H
#define MZ2500_FILE_STREAM_PROTOCOL_H
#include <cstddef>
#include <cstdint>
namespace mzpico { namespace file { namespace stream {
constexpr std::size_t data_bytes=512;
constexpr std::size_t max_reply_bytes=14+data_bytes;
constexpr uint16_t begin=50,next=51,stop=52;
constexpr uint32_t capability=0x400;
constexpr uint16_t write_block=53;
constexpr std::size_t write_bytes=256,write_payload_bytes=30+write_bytes,write_frame_bytes=12+write_payload_bytes;
constexpr uint32_t write_capability=0x800;
}}}
#endif
