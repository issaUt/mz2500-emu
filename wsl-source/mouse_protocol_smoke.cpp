#include "serial_sio.h"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "windows_serial.h"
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

int main(){run<SerialSio<NullWire>>();
#ifdef _WIN32
run<WindowsSerial>();
#endif
}
