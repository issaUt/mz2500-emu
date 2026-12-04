#ifndef MZ2500_MIDI_HOST_PROTOCOL_H
#define MZ2500_MIDI_HOST_PROTOCOL_H
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace mzpico { namespace midi_host {
constexpr unsigned capacity_limit=64, message_limit=31, header_size=29, frame_limit=62;
constexpr unsigned staging_capacity_limit=128;
// HELLO only: bits 63..16 are "PMD1ST", bits 15..0 request native staging slots.
// NOTE.vm_us remains the VM acceptance timestamp; legacy HELLO uses zero.
constexpr uint64_t staging_cookie=UINT64_C(0x504d443153540000);
constexpr uint64_t management_cookie=UINT64_C(0x504d443153430000);
inline bool requests_management(uint64_t value){return value==(management_cookie|staging_capacity_limit);}
inline uint64_t staging_request(unsigned capacity,bool management=false) {
    return capacity==staging_capacity_limit?(management?management_cookie:staging_cookie)|uint64_t(capacity):0;
}
inline unsigned requested_staging(uint64_t hello_vm_us) {
    return hello_vm_us==staging_request(staging_capacity_limit) || requests_management(hello_vm_us)?staging_capacity_limit:0;
}
static_assert(staging_capacity_limit<=255,"READY capacity is one byte");
enum class Kind : uint8_t {Hello=1,Reset=2,Note=3,Stop=4,Control=5,Ready=0x81,Complete=0x82,Fault=0x83,ControlReply=0x85};
enum class Profile : uint8_t {Din31250=0,Host=1};
struct Frame {
    Kind kind=Kind::Hello;
    uint64_t session=0,vm_us=0;
    uint32_t generation=0,sequence=0;
    uint8_t size=0;
    std::array<uint8_t,message_limit> data{{}};
};
inline bool valid_message(const uint8_t* p,std::size_t n) {
    if(!n)return false;
    if(p[0]==0xf0) {
        if(n<2 || n>message_limit || p[n-1]!=0xf7)return false;
        for(std::size_t i=1;i+1<n;++i)if(p[i]>127)return false;
        return true;
    }
    if(p[0]<0x80 || p[0]>=0xf0)return false;
    if(n!=std::size_t((p[0]&0xf0)==0xc0 || (p[0]&0xf0)==0xd0?2:3))return false;
    for(std::size_t i=1;i<n;++i)if(p[i]>127)return false;
    return true;
}
inline uint64_t get(const uint8_t* p,unsigned n) {
    uint64_t value=0;for(unsigned i=0;i<n;++i)value|=uint64_t(p[i])<<(i*8);return value;
}
inline void put(uint8_t* p,uint64_t value,unsigned n) {
    for(unsigned i=0;i<n;++i)p[i]=uint8_t(value>>(i*8));
}
inline std::vector<uint8_t> encode(const Frame& f) {
    if(f.size>message_limit)return {};
    std::vector<uint8_t> out(2+header_size+f.size,0);
    put(out.data(),out.size()-2,2);
    out[2]='P';out[3]='M';out[4]='D';out[5]='1';out[6]=uint8_t(f.kind);
    put(out.data()+7,f.session,8);put(out.data()+15,f.generation,4);
    put(out.data()+19,f.sequence,4);put(out.data()+23,f.vm_us,8);
    for(unsigned i=0;i<f.size;++i)out[31+i]=f.data[i];
    return out;
}
class Decoder {
    std::array<uint8_t,frame_limit> bytes_{{}};
    unsigned used_=0,wanted_=2;
    bool bad_=false;
    const char* failure_reason_="none";
public:
    bool bad()const{return bad_;}
    unsigned buffered()const{return used_;}
    const char* failure_reason()const{return failure_reason_;}
    void clear(){used_=0;wanted_=2;bad_=false;failure_reason_="none";}
    template<class Callback> bool feed(const uint8_t* data,std::size_t n,Callback complete) {
        if(bad_)return false;
        for(std::size_t i=0;i<n;++i) {
            bytes_[used_++]=data[i];
            if(used_==2) {
                const auto length=unsigned(get(bytes_.data(),2));
                if(length<header_size || length>header_size+message_limit){bad_=true;failure_reason_="length";return false;}
                wanted_=length+2;
            }
            if(used_!=wanted_ || wanted_==2)continue;
            if(bytes_[2]!='P' || bytes_[3]!='M' || bytes_[4]!='D' || bytes_[5]!='1'){bad_=true;failure_reason_="magic";return false;}
            Frame f;f.kind=Kind(bytes_[6]);f.session=get(bytes_.data()+7,8);
            f.generation=uint32_t(get(bytes_.data()+15,4));f.sequence=uint32_t(get(bytes_.data()+19,4));
            f.vm_us=get(bytes_.data()+23,8);f.size=uint8_t(wanted_-2-header_size);
            for(unsigned b=0;b<f.size;++b)f.data[b]=bytes_[31+b];
            used_=0;wanted_=2;
            if(!complete(f)){bad_=true;failure_reason_="callback";return false;}
        }
        return true;
    }
};
}}
#endif
