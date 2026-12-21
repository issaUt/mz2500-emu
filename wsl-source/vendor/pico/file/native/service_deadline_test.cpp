#include "pico_core.h"
#include "file/profile.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>
using namespace mzpico;
static Result send(Core& c,Command cmd,const std::vector<uint8_t>& data){c.write(3,uint8_t(data.size()));c.write(4,uint8_t(data.size()>>8));for(auto x:data)c.write(0,x);c.write(2,uint8_t(cmd));auto result=Result(c.read(2));unsigned n=c.read(3)|(unsigned(c.read(4))<<8);while(n--)c.read(0);c.write(1,Ack);return result;}
static std::vector<uint8_t> frame(uint16_t svc,uint32_t id){Header h;h.epoch=1;h.request_id=id;h.service=svc;h.operation=14;return encode(h,std::vector<uint8_t>(8,0));}
int main(){
 auto config=file::profile(file::Float|file::ReadonlyFile,0,false,false);config.job_timeout_us=1000000;config.epoch_seed=1;
 Core c(config);assert(send(c,Command::Submit,frame(0x4649,1))==Result::Ok);assert(send(c,Command::Submit,frame(0x4650,1))==Result::Ok);
 Request f,p;assert(c.take_pending(0x4649,f));assert(c.take_pending(0x4650,p));c.advance_to(2000000);
 assert(c.running(f.ticket));assert(!c.running(p.ticket));assert(!c.complete(p.ticket,0,{}));assert(c.complete(f.ticket,0,{}));
 auto fetch=frame(0x4649,1);fetch.resize(header_size);fetch[10]=fetch[11]=0;assert(send(c,Command::Fetch,fetch)==Result::Ok);assert(send(c,Command::Submit,frame(0x4649,2))==Result::Ok);assert(c.take_pending(0x4649,f));
 c.advance_to(31999999);assert(c.running(f.ticket));c.advance_to(32000000);assert(!c.running(f.ticket));assert(!c.complete(f.ticket,0,{}));
 for(auto& spec:config.services){spec.timeout_us=0;}
 Core inherited(config);assert(send(inherited,Command::Submit,frame(0x4649,1))==Result::Ok);assert(inherited.take_pending(0x4649,f));inherited.advance_to(1000000);assert(!inherited.running(f.ticket));
 std::cout<<"PASS FILE 30s override, FLOAT 1s unchanged, inherited defaults, bounded expiry, late reply refused\n";
}
