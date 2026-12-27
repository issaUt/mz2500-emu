#include "core/compat_boot_keys.h"
#include <vector>
#include <algorithm>
#include <stdexcept>
#include <cstring>
#include <iostream>
static void check(bool ok){if(!ok)throw std::runtime_error("compat boot keys mismatch");}
int main(){
    std::vector<std::uint8_t> rom(0x8000);
    check(!has_compat_boot_keys(rom.data(),rom.size()));
    std::memcpy(rom.data()+0x7fe0,"IPL_COMPAT",10);
    rom[0x7feb]=1;rom[0x7fec]=0x79;rom[0x7fed]=2;
    check(has_compat_boot_keys(rom.data(),rom.size()));
    rom[0x7fec]=0x77;check(!has_compat_boot_keys(rom.data(),rom.size()));
    std::fill(rom.begin()+0x7fea,rom.end(),0);
    std::memcpy(rom.data()+0x7fea," r632",5);check(has_compat_boot_keys(rom.data(),rom.size()));
    rom.back()=1;check(!has_compat_boot_keys(rom.data(),rom.size()));
    for(unsigned saved=0;saved<4;++saved)for(int once=-1;once<4;++once){
        CompatBootKeys keys(true,saved,once);
        const unsigned selected=once<0?saved:unsigned(once);
        const unsigned cols[]{0x55,0x53,0x54}, masks[]{1,2,0x40};
        for(unsigned i=0;i<3;++i){
            const auto value=keys.read(cols[i],255,0,true,218000+i*60);
            check(value==(selected==i+1?255u&~masks[i]:255u));
            if(selected==i+1)break;
        }
        check(!keys.active());
        for(unsigned col:cols)check(keys.read(col,255,0,true,230000)==255);
    }
    for(unsigned physical=1;physical<8;++physical){
        CompatBootKeys keys(true,CompatBootKeys::Hdd,CompatBootKeys::Menu);
        const unsigned cols[]{0x55,0x53,0x54}, masks[]{1,2,0x40};
        for(unsigned i=0;i<3;++i){
            const auto value=keys.read(cols[i],255,physical,true,218000+i*60);
            check(value==((physical&(1u<<i))?255u&~masks[i]:255u));
            if(physical&(1u<<i))break;
        }
        check(!keys.active());
    }
    CompatBootKeys unsupported(false,1,-1);
    check(unsupported.read(0x55,255,1,true,1)==255);
    CompatBootKeys ram(true,1,-1);
    check(ram.read(0x55,255,0,false,218000)==255);
    check(ram.read(0x55,255,0,true,CompatBootKeys::deadline)==255&&!ram.active());
    CompatBootKeys canceled(true,2,-1);
    check(canceled.read(0x55,255,0,true,1)==255);
    check(canceled.read(0x48,255,0,true,2)==255);
    check(canceled.read(0x53,255,0,true,3)==255&&!canceled.active());
    CompatBootKeys restored(true,1,-1);restored.cancel();
    check(restored.read(0x55,255,0,true,1)==255);
    std::cout<<"PASS: feature ID, physical/once/saved priority, scan-only pulses, expiration, cancel\n";
}
