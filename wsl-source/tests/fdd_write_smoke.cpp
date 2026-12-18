#include "devices/boot_floppy.h"
#include "devices/floppy_image_file.h"
#include <stdexcept>
#include <iostream>
static void check(bool v){if(!v)throw std::runtime_error("FDD write test failed");}
static std::vector<std::uint8_t> disk(){
 std::vector<std::uint8_t> b(0x2b0+2*(16+256));auto put=[&](unsigned at,unsigned n,unsigned count){for(unsigned i=0;i<count;++i)b[at+i]=n>>(8*i);};
 put(0x1c,b.size(),4);put(0x20,0x2b0,4);b[0x1b]=0x10;
 for(unsigned n=0;n<2;++n){unsigned p=0x2b0+n*272;b[p+2]=n+1;b[p+3]=1;put(p+4,2,2);put(p+14,256,2);std::fill_n(b.begin()+p+16,256,0x11*(n+1));}return b;
}
static void begin(BootFloppy& f,unsigned cmd,unsigned sector){f.write(0xda,sector^255,1000);f.write(0xd8,cmd^255,1000);}
static void data(BootFloppy& f,unsigned value,unsigned n=256){for(unsigned i=0;i<n;++i)f.write(0xdb,value^255,10000+300*i);}
int main(int argc,char**argv){
 check(argc==2);auto root=std::filesystem::path(argv[1]);std::filesystem::create_directories(root);auto path=root/"test.D88";auto b=disk();{std::ofstream o(path,std::ios::binary);o.write((const char*)b.data(),b.size());}
 check(!floppy_mount_readonly(path,b,false));check(floppy_mount_readonly(path,b,true));
 check(floppy_mount_readonly(path,b,false,false));
 auto protected_header=b;protected_header[0x1a]=0x10;check(floppy_mount_readonly(path,protected_header,false));
#ifdef _WIN32
 const auto attributes=GetFileAttributesW(path.c_str());check(attributes!=INVALID_FILE_ATTRIBUTES);
 check(SetFileAttributesW(path.c_str(),attributes|FILE_ATTRIBUTE_READONLY)!=0);
 check(floppy_mount_readonly(path,b,false));
 check(SetFileAttributesW(path.c_str(),attributes)!=0);
 check(!floppy_mount_readonly(path,b,false));
#endif
 BootFloppy f(b);unsigned commits=0;bool fail=false;
 f.set_writer([&](const auto& next){if(fail)return false;if(!save_floppy_image(path,b,next))return false;b=next;++commits;return true;});
 begin(f,0xa0,1);check((f.read(0xd8,10000)&0x40)==0);check(!f.reading_sector());check(commits==0);
 begin(f,0x80,1);for(unsigned i=0;i<256;++i)check((f.read(0xdb,2300+192*i)^255)==0x11);check(f.read(0xd8,100000)==0xff);
 check(f.set_write_protected(false));begin(f,0xa0,1);check(f.reading_sector());check(!f.set_write_protected(true));
 data(f,0x33);check(!f.reading_sector());check(commits==1);check(b[0x2c0]==0x33);
 begin(f,0x80,1);for(unsigned i=0;i<256;++i)check((f.read(0xdb,2300+192*i)^255)==0x33);
 // Compatibility IPL can start reading several byte periods after the first DRQ.
 begin(f,0x80,1);
 for(unsigned i=0;i<256;++i)check((f.read(0xdb,2800+192*i)^255)==0x33);
 check(f.read(0xd8,100000)==0xff);
 // Polling during the initial search must leave the start of the sector intact.
 auto delayed_image = disk();
 delayed_image[0x2c0] = 0x42;
 BootFloppy delayed(delayed_image);
 begin(delayed,0x94,1);
 check((delayed.read(0xd8,3000)&3)==2);
 unsigned first_ready=3000;while(first_ready<200000&&(delayed.read(0xd8,first_ready)&3)!=0)first_ready+=6;
 check(first_ready<200000);check((delayed.read(0xdb,first_ready)^255)==0x42);
 // Verify-mode read-multiple advances without consuming the data register.
 begin(f,0x90,1);unsigned verify_ready=1000;while(verify_ready<200000&&(f.read(0xd8,verify_ready)&3)!=0)verify_ready+=6;check(verify_ready<200000);
 const auto verify_tick=verify_ready+260*192;check((f.read(0xda,verify_tick)^255)==2);check((f.read(0xd8,verify_tick)&4)==0);f.write(0xd8,0x2f,verify_tick);
 // Unconsumed final sector must still perform the next-ID search, not report RNF immediately.
 begin(f,0x90,2);
 const auto missing_tick=1000+6400*6+256*192+192;
 check((f.read(0xd8,missing_tick)&1)==0); // Busy while searching for absent sector 3.
 check((f.read(0xd8,missing_tick+6000000+100)&0x10)==0); // Search eventually fails with RNF.
 begin(f,0x90,2);
 check((f.read(0xd8,missing_tick)&1)==0);
 f.write(0xd8,0x2f,missing_tick+100); // Guest can terminate the search normally.
 check((f.read(0xd8,missing_tick+200)&0x11)==0x11); // Not busy, no RNF.
 // Partial sector is never published, including force interrupt.
 begin(f,0xa0,1);data(f,0x44,100);f.write(0xd8,0x2f,50000);check(commits==1&&b[0x2c0]==0x33);
 // Persistence failure reports write fault and leaves in-memory and on-disk bytes unchanged.
 fail=true;begin(f,0xa0,1);data(f,0x55);check((f.read(0xd8,100000)&0x20)==0);check(commits==1&&b[0x2c0]==0x33);fail=false;
 // Multi-sector writes publish each completed sector; RNF completes at the track boundary.
 begin(f,0xb0,1);data(f,0x66,512);check(commits==3);check(b[0x2c0]==0x66&&b[0x3d0]==0x66);check(!f.reading_sector());
 begin(f,0xa1,2);data(f,0x77);check(b[0x3c0+7]==0x10);check(b[0x3c0+8]==0);
 check(f.set_write_protected(true));begin(f,0xa0,1);check(!f.reading_sector());
 b[0x1a]=0x10;check(!f.set_write_protected(false));check(!floppy_writable(path,b));b[0x1a]=0;
 // Reopen actually persisted data and metadata; no stage directories remain.
 std::ifstream in(path,std::ios::binary);std::vector<std::uint8_t> actual{std::istreambuf_iterator<char>(in),{}};check(actual==b);
 auto external=b;external.back()^=1;{std::ofstream o(path,std::ios::binary);o.write((const char*)external.data(),external.size());}
 check(!save_floppy_image(path,b,b));
 for(auto& e:std::filesystem::directory_iterator(root))check(e.path().filename().u8string().find(".mz2500-fd-")!=0);
 for(unsigned media:{0u,0x10u,0x20u}) for(unsigned size:{128u,256u,512u,1024u}) {
  auto image=disk();image.resize(0x2b0+16+size);image[0x1b]=media;
  for(unsigned i=0;i<4;++i)image[0x1c+i]=image.size()>>(8*i);
  image[0x2b0+4]=1;image[0x2b0+14]=size&255;image[0x2b0+15]=size>>8;
  BootFloppy q(image);q.set_writer([&](const auto& n){image=n;return true;});check(q.set_write_protected(false));
  begin(q,0xa0,1);data(q,0x5a,size);check(!q.reading_sector());
  begin(q,0x80,1);for(unsigned i=0;i<size;++i)check((q.read(0xdb,2250+(media==0x20?96:192)*i)^255)==0x5a);
 }
 // Format one track as 512-byte sectors and reopen the resized D88.
 auto formatted = blank_floppy_image(true);
 const auto format_path = root / "format.D88";
 {
  std::ofstream out(format_path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(formatted.data()), formatted.size());
 }
 BootFloppy formatter(formatted);
 formatter.set_writer([&](const auto& next) {
  if (!save_floppy_image(format_path, formatted, next)) return false;
  formatted = next;
  return true;
 });
 check(formatter.set_write_protected(false));
 const auto original_size = formatted.size();
 begin(formatter, 0xf4, 1);
 const std::vector<std::uint8_t> id{0xf5, 0xf5, 0xf5, 0xfe, 0, 0, 1, 2, 0xf7};
 auto tick = 2200u;
 const auto write_format_byte = [&](unsigned value) {
  formatter.write(0xdb, value ^ 255, tick);
  tick += value == 0xf7 ? 384 : 192;
 };
 for (const auto byte : id) write_format_byte(byte);
 formatter.write(0xd8, 0x2f, tick);
 check(formatted.size() == original_size);
 begin(formatter, 0xf4, 1);
 tick = 2200;
 for (const auto byte : id) write_format_byte(byte);
 for (const auto byte : {0xf5, 0xf5, 0xf5, 0xfb}) write_format_byte(byte);
 for (unsigned i = 0; i < 512; ++i) write_format_byte(0xe5);
 write_format_byte(0xf7);
 check(formatter.read(0xd8, 1202200) == 0xff);
 check(formatted.size() == original_size - 16 * (16 + 256) + 16 + 512);
 std::ifstream formatted_file(format_path, std::ios::binary);
 const std::vector<std::uint8_t> reopened{std::istreambuf_iterator<char>(formatted_file), {}};
 check(reopened == formatted);
 begin(formatter, 0x80, 1);
 for (unsigned i = 0; i < 512; ++i) check((formatter.read(0xdb, 2200 + i * 192) ^ 255) == 0xe5);
 formatter.write(0xdd, 1, 1000);
 begin(formatter, 0x80, 1);
 check(formatter.sector_size == 256 && formatter.reading_sector());

 auto crc_disk = disk();
 crc_disk[0x2b0 + 8] = 0xb0;
 BootFloppy crc_reader(crc_disk);
 begin(crc_reader, 0x80, 1);
 for (unsigned i = 0; i < 256; ++i) crc_reader.read(0xdb, 2200 + i * 192);
 crc_reader.write(0xd8, 0x2f, 100000);
 check(crc_reader.read(0xd8, 100010) == 0xf7);
 std::cout<<"PASS FDD sector write/read, multi-sector, protection, abort, save failure, external change, D88 persistence\n";
}
