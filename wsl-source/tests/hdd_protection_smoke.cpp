#include "devices/boot_sasi.h"
#include "sdl/sdl_preferences.h"
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <iostream>
static void require(bool ok) { if(!ok) throw std::runtime_error("HDD protection test failed"); }
static void command(BootSasi& s,unsigned op,unsigned unit) {
 s.write(0xa4,1);s.write(0xa5,0x20);s.write(0xa5,0);
 for(unsigned v : {op,unit<<5,0u,0u,1u,0u}) s.write(0xa4,v);
}
static unsigned finish(BootSasi& s) { auto result=s.read(0xa4);s.read(0xa4);return result; }
static void write(BootSasi& s,unsigned unit,unsigned value,bool ok) {
 command(s,0x0a,unit);
 if(ok) for(unsigned i=0;i<256;++i) s.write(0xa4,value);
 require(finish(s)==(ok?0u:2u));
}
static void read(BootSasi& s,unsigned unit,unsigned expected) {
 command(s,8,unit);for(unsigned i=0;i<256;++i) require(s.read(0xa4)==expected);require(finish(s)==0);
}
int main(int argc,char** argv) {
 require(argc==2);auto root=std::filesystem::path(argv[1]);std::filesystem::create_directories(root);
 auto a=root/"a.HDD",b=root/"b.HDD",bad=root/"invalid.HDD";
 {std::ofstream out(a,std::ios::binary);out<<std::string(512,'A');}
 {std::ofstream out(b,std::ios::binary);out<<std::string(512,'B');}
 {std::ofstream out(bad,std::ios::binary);out<<"bad";}
 auto settings=root/"settings.ini";
 { SdlPreferences p(settings);p.set("hd1_write_protect","1");require(p.save());p.set("hd1_write_protect","0");require(p.save()); }
 { SdlPreferences p(settings);require(p.get("hd1_write_protect")=="0");require(p.get("hd2_write_protect","1")=="1"); }
 BootSasi s;require(s.open(a,false,0));require(s.open(b,false,1));
 write(s,0,1,false);read(s,0,'A'); // initial protection
 require(s.open(a,true,0));write(s,0,0x55,true);read(s,0,0x55);
 write(s,1,1,false);read(s,1,'B'); // independent drive
 require(!s.open(bad,true,0));require(!s.open(root/"missing.HDD",true,0));
 write(s,0,0x66,true);read(s,0,0x66); // failed reopen retains old stream/mode
 command(s,8,0);require(s.busy());require(!s.open(a,false,0));
 for(unsigned i=0;i<256;++i) require(s.read(0xa4)==0x66);require(finish(s)==0);
 write(s,0,0x77,true); // busy rejection retains old mode
 require(s.open(a,false,0));write(s,0,0x88,false);read(s,0,0x77);
 require(s.open(b,true,1));write(s,1,0x99,true);read(s,1,0x99);
 using Result = BootSasi::UnmountResult;
 command(s,0x0a,1);
 require(s.unmount(1)==Result::busy);
 for(unsigned i=0;i<256;++i) s.write(0xa4,0x55);
 require(finish(s)==0);
 require(s.unmount(1)==Result::ok);
 // Windows denies rename while the fstream still holds the file open.
 auto moved=root/"unmounted.HDD";
 std::filesystem::rename(b,moved);
 { std::ifstream in(moved,std::ios::binary); std::string bytes(512,0);
   require(bool(in.read(bytes.data(),512)));
   require(bytes==std::string(256,'U')+std::string(256,'B')); }
 std::filesystem::rename(moved,b);
 command(s,8,1);require(finish(s)==2);
 read(s,0,0x77);
 require(s.unmount(0)==Result::ok);
 require(s.unmount(0)==Result::ok);
 require(s.open(b,true,1));read(s,1,0x55);
 std::cout<<"PASS HDD protection: RO/RW, independent drives, invalid/missing reopen rollback, busy, re-protect\n";
}
