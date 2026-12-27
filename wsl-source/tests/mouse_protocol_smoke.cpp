#include "devices/serial_sio.h"
#include "sdl/iocs_mouse.h"
#include "sdl/mouse_input_session.h"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "windows/windows_serial.h"
#endif
#include <stdexcept>
#include <iostream>
struct NullWire {bool connected()const{return false;}unsigned generation()const{return 0;}int receive(){return -1;}void send(unsigned){}bool writable()const{return true;}unsigned signals()const{return 0;}void clear_receive(){}bool configure(unsigned,unsigned,unsigned,unsigned,bool,bool,bool){return false;}};
static void check(bool x){if(!x)throw std::runtime_error("mouse protocol mismatch");}
template<class Sio> void run(){
 Sio s;
 auto reg=[&](unsigned n,unsigned v,unsigned t=0){s.write(0xa3,n,t);s.write(0xa3,v,t);};
 auto request=[&](unsigned t){reg(5,0xe8,t);reg(5,0x68,t);};
 reg(1,0x14);reg(2,0xe0);reg(3,0xc1);reg(4,0x44);reg(5,0x68);
 s.mouse.move(3,-2,3);request(0);s.advance(10000);check(!(s.read(0xa3,10000)&1)&&!s.interrupt_pending());
 s.mouse.selected=true;request(11000);s.advance(14124);check(!s.interrupt_pending());s.advance(14125);s.write(0xa3,2,14125);check(s.read(0xa3,14125)==0xe4);
 for(unsigned i=0;i<3;++i){unsigned t=14125+i*3125;s.advance(t);check(s.interrupt_pending());check(s.acknowledge()==0xe4);check(s.read(0xa2,t)==(i==0?3:i==1?3:254));s.reti();}
 check(!s.interrupt_pending());reg(5,0x68,22000);s.advance(30000);check(!s.interrupt_pending());
 s.mouse.move(200,-200,1);request(31000);
 for(unsigned i=0;i<3;++i){unsigned t=34125+i*3125;s.advance(t);check(s.interrupt_pending());check(s.acknowledge()==0xe4);check(s.read(0xa2,t)==(i==0?0x91:i==1?200:56));s.reti();}
 s.mouse.move(5,5,3);s.mouse.release();request(45000);s.advance(48125);check(s.acknowledge()==0xe4);check(s.read(0xa2,48125)==0);
 s.write(0xa3,0x18,48126);check(s.interrupt_in_service());check(!s.interrupt_pending());s.reti();check(!s.interrupt_in_service());
 reg(1,0x0c);reg(2,0xe0);reg(3,0xc1);reg(4,0x44);reg(5,0x68);request(50000);
 s.advance(53125);check(s.acknowledge()==0xe4);s.read(0xa2,53125);s.reti();s.advance(56250);check(!s.interrupt_pending());check(s.read(0xa3,56250)&1);s.write(0xa3,0x20,56251);check(s.interrupt_pending());
 std::cout<<"mouse: selection, DTR edge, serial timing, buttons/deltas/overflow, RX vector, first-character mode, release, RETI passed\n";
}

static void host_input_boundaries(){
 MouseInputSession session;check(session.update(0,false,false));check(!session.update(0,false,false));check(session.update(1,true,false));check(session.update(1,true,true));check(session.update(2,true,true));
 SioMouse m;m.selected=true;int remaining=40;bool settled=false;
 m.absolute_input=[&](int& x,int& y){x=remaining;y=0;return true;};m.absolute_ready=[&]{return settled;};m.move(0,0,4);
 const auto packet=[&](unsigned tick){m.request(tick,1);m.advance(tick+3,1,true);return std::array<unsigned,3>{m.read(),m.read(),m.read()};};
 check(packet(0)[0]==0);remaining=0;settled=true;check(packet(10)[0]==1);check(packet(20)[0]==0);
 m.absolute_input={};m.absolute_ready={};m.move(0,0,1);m.move(0,0,0);check(packet(30)[0]==1);check(packet(40)[0]==0);
 m.move(100,100,5);m.release();check((packet(50)==std::array<unsigned,3>{0,0,0}));
 m.absolute_input=[](int&,int&){return false;};m.absolute_ready=[]{return false;};
 m.move(12,-7,1);check((packet(60)==std::array<unsigned,3>{1,12,249}));
 m.move(0,0,0);check(packet(70)[0]==0);
 m.move(0,0,2);check(packet(80)[0]==2);m.move(0,0,0);check(packet(90)[0]==0);
 m.move(0,0,4);check(packet(100)[0]==1);check(packet(110)[0]==0);
 std::cout<<"mouse: capture/IOCS handover reset, delayed tap, short click and release passed\n";
}
static void mouse_descriptor(){
 std::array<unsigned char,0x10000> ram{};
 const auto put=[&](unsigned a,int v){ram[a]=v;ram[a+1]=v>>8;};
 const auto read=[&]{return IocsMouseSnapshot::read(ram,true);};
 for(int bank:{2,5}){
  const int base=bank*8192,entry=0x4100+bank*16,p=base+entry-0x4000+24;
  ram[0x470]=bank;put(0x46e,entry);
  const unsigned char tag[]={'M','Z','M','S',1,16};
  std::copy_n(tag,6,ram.begin()+p);
  put(p+6,1);put(p+8,23+bank);put(p+10,70);put(p+12,320);put(p+14,200);
  put(base+23+bank,0xfffe);put(base+70,190);
  check(!read().valid);ram[base+1]=2;
  auto s=read();check(s.valid && s.x==-2 && s.y==190 && s.max_x==319 && s.max_y==199);
  check((s.correction(310,0)==std::array<int,2>{127,-128}));
  check(!IocsMouseSnapshot::read(ram,false).valid);
  ram[p+4]=2;check(!read().valid);ram[p+4]=1;
  put(p+8,8191);check(!read().valid);
  put(0x46e,0x5fff);check(!read().valid);
 }
 ram[0x470]=0xff;put(0x46e,0x4100);check(!read().valid);
 ram[0x470]=7;put(0x46e,0x4702);
 const unsigned char getters[]={0x2a,0xbb,0x4a,0xb7,0xc9,0x2a,0xbd,0x4a,0xb7,0xc9};
 std::copy_n(getters,10,ram.begin()+0xe940);
 ram[0x2493]=1;ram[0xeb70]=ram[0xeb71]=8;put(0xead4,639);put(0xead6,399);
 check(read().valid && read().correction(300,0)[0]==255);
}
int main(){mouse_descriptor();host_input_boundaries();run<SerialSio<NullWire>>();
#ifdef _WIN32
run<WindowsSerial>();
#endif
}
