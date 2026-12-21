#include "pico_core.h"
#include "file/profile.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>
using namespace mzpico;
using Bytes=std::vector<uint8_t>;
static void p16(Bytes& b,uint16_t n){b.push_back(uint8_t(n));b.push_back(uint8_t(n>>8));}
static void p32(Bytes& b,uint32_t n){p16(b,uint16_t(n));p16(b,uint16_t(n>>16));}
static Bytes begin(uint32_t id,uint32_t length){Header h;h.epoch=1;h.request_id=id;h.service=0x4649;h.operation=50;
 Bytes b{1,0,0,0};p32(b,9);b.insert(b.end(),8,1);p32(b,0);p32(b,length);return encode(h,b);}
struct Reply{Result code;Bytes data;};
static Reply send(Core& c,Command cmd,const Bytes& b={}){
 c.write(3,uint8_t(b.size()));c.write(4,uint8_t(b.size()>>8));for(auto n:b)c.write(0,n);c.write(2,uint8_t(cmd));
 auto code=Result(c.read(2));auto count=unsigned(c.read(3))|(unsigned(c.read(4))<<8);Bytes out;
 while(count--){out.push_back(c.read(0));}
 c.write(1,Ack);return {code,out};
}
static Bytes opened(uint32_t n){Bytes b{1,0,8,0};p32(b,9);p32(b,0);b.insert(b.end(),{1,0,0,2});p32(b,n);return b;}
int main(){
 auto config=file::profile(file::ReadonlyFile,0,false,false);config.job_timeout_us=10000;for(auto& spec:config.services)if(spec.id==0x4649)spec.timeout_us=10000;Core c(config);
 assert(send(c,Command::FileStreamBegin,begin(1,1025)).code==Result::Ok);
 Request open;assert(c.take_pending(0x4649,open) && open.operation==50);
 assert(send(c,Command::FileStreamRead).code==Result::InProgress);
 assert(c.complete(open.ticket,0,opened(1025)));assert(!c.complete(open.ticket,0,opened(1025)));
 Bytes got;
 for(unsigned at=0;at<1025;){
  assert(send(c,Command::FileStreamRead).code==Result::InProgress);
  Request chunk;assert(c.take_pending(0x4649,chunk) && chunk.operation==51);
  assert(!c.complete(open.ticket,0,opened(1025))); // Old callback cannot satisfy next block.
  const unsigned n=(std::min)(512u,1025-at);Bytes body;
  for(unsigned i=0;i<n;i++)body.push_back(uint8_t(at+i));
  assert(c.complete(chunk.ticket,0,body));Request unexpected;
  assert(!c.take_pending(0x4649,unexpected)); // Consumer backpressure, no prefetch/cache.
  assert(c.job_count(0x4649)==0); // Ordinary FILE jobs can run between chunks.
  auto reply=send(c,Command::FileStreamRead);assert(reply.code==Result::Ok && reply.data==body);
  got.insert(got.end(),reply.data.begin(),reply.data.end());at+=n;
 }
 auto end=send(c,Command::FileStreamRead);assert(end.code==Result::FileStreamEnd && end.data.size()==8);
 assert(send(c,Command::FileStreamRead).code==Result::NoJob);
 assert(send(c,Command::FileStreamBegin,begin(1,1)).code==Result::DuplicateId);
 // A paused consumer has no backend timeout; each requested operation does.
 assert(send(c,Command::FileStreamBegin,begin(2,512)).code==Result::Ok);Request b;
 assert(c.take_pending(0x4649,b));assert(c.complete(b.ticket,0,opened(512)));c.advance_to(20000);
 assert(send(c,Command::FileStreamRead).code==Result::InProgress);assert(c.take_pending(0x4649,b));
 assert(send(c,Command::FileStreamStop).code==Result::InProgress);Request late=b;
 assert(c.complete(b.ticket,0,Bytes(512,7)));assert(c.take_pending(0x4649,b) && b.operation==52);
 assert(!c.complete(late.ticket,0,Bytes(512,7)));assert(c.complete(b.ticket,0,Bytes(12,0)));
 assert(send(c,Command::FileStreamStop).code==Result::Ok);
 assert(send(c,Command::FileStreamBegin,begin(3,512)).code==Result::Ok);assert(c.take_pending(0x4649,b));
 c.advance_to(40000);assert(!c.running(b.ticket));assert(!c.complete(b.ticket,0,opened(512)));
 assert(send(c,Command::FileStreamRead).code==Result::FileStreamError);
 c.reset();assert(!c.complete(b.ticket,0,opened(512)));
 std::cout<<"PASS stream range, 512/512/1, raw bytes, backpressure, EOF, cancellation, timeout, stale callback/reset\n";
}
