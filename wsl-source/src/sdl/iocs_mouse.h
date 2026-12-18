#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
// Read-only snapshot of the standard MZ-2500 IOCS mouse workspace.
// Verify the standard getter signatures or the self-describing MZMS record.
struct IocsMouseSnapshot {
 bool byte_delta=false,valid=false,visible=false,divisor_gain=true; int x=0,y=0,min_x=0,min_y=0,max_x=639,max_y=399,gain_x=8,gain_y=8,screen_width=640,screen_height=400;
 template<class Ram> static IocsMouseSnapshot read(const Ram& ram,bool mz2500) {
  IocsMouseSnapshot s;
  constexpr std::array<unsigned char,10> getters{0x2a,0xbb,0x4a,0xb7,0xc9,0x2a,0xbd,0x4a,0xb7,0xc9};
  if(!mz2500 || ram.size()<0x10000)return s;
  const auto word=[&](unsigned a){return int(ram[a])|(int(ram[a+1])<<8);};
  s.screen_width=word(0xd25)+1;s.screen_height=word(0xd27)+1;
  const auto entry=word(0x46e);const auto bank=ram[0x470];
  // The IOCS 7Ah vector selects the bank. All offsets stay inside its 8 KiB.
  if(entry>=0x4000 && entry<=0x6000-24-16 && bank<0x20 && ram.size()>=(unsigned(bank)+1)*8192){
   const unsigned base=unsigned(bank)*8192;
   const unsigned p=base+(entry-0x4000)+24;
   constexpr std::array<unsigned char,6> tag{'M','Z','M','S',1,16};
   if(std::equal(tag.begin(),tag.end(),ram.begin()+p)){
    const int owner=word(p+6),x=word(p+8),y=word(p+10);
    const int width=word(p+12),height=word(p+14);
    if(owner>=8192 || x>8190 || y>8190 || !width || !height || width>2048 || height>2048)return s;
    s.valid=ram[base+owner]==2;
    s.x=std::int16_t(word(base+x));s.y=std::int16_t(word(base+y));
    s.screen_width=width;s.screen_height=height;
    s.max_x=width-1;s.max_y=height-1;
    s.byte_delta=true;
    return s;
   }
  }
  const bool original=bank==7 && entry==0x4702 && std::equal(getters.begin(),getters.end(),ram.begin()+0xe940);
  constexpr std::array<unsigned char,8> getters2{0x2a,0x67,0x48,0xc9,0x2a,0x69,0x48,0xc9};
  const bool alternate=bank==7 && entry==0x4800 && std::equal(getters2.begin(),getters2.end(),ram.begin()+0xead8);
  if(!original&&!alternate)return s;
  if(original){
   s.x=word(0xeabb);s.y=word(0xeabd);s.min_x=word(0xeac2);s.min_y=word(0xeac4);
   s.max_x=word(0xead4);s.max_y=word(0xead6);s.gain_x=ram[0xeb70];s.gain_y=ram[0xeb71];
   s.valid=(ram[0x2493]&1)!=0;s.visible=(ram[0x2493]&2)!=0;
  }else{
   s.x=word(0xe867);s.y=word(0xe869);s.min_x=word(0xe87d);s.min_y=word(0xe87f);
   s.max_x=word(0xe881);s.max_y=word(0xe883);s.gain_x=ram[0xe873];s.gain_y=ram[0xe876];
   s.divisor_gain=false;s.valid=ram[0x2430]!=0;s.visible=ram[0x2493]!=0;
  }
  s.valid=s.valid && s.min_x<=s.max_x && s.min_y<=s.max_y && s.max_x<2048 && s.max_y<2048 && s.gain_x && s.gain_y && s.screen_width>0 && s.screen_width<=2048 && s.screen_height>0 && s.screen_height<=2048;
  return s;
 }
 std::array<int,2> correction(int target_x,int target_y) const {
  const auto axis=[&](int delta,int gain){if(!delta)return 0; if(byte_delta)return std::clamp(delta,-128,127); const int magnitude=divisor_gain?(std::abs(delta)*gain+7)/8:(std::abs(delta)*8+gain-1)/gain;return std::clamp(delta<0?-magnitude:magnitude,-256,255);};
  return {axis(std::clamp(target_x,min_x,max_x)-x,gain_x),axis(std::clamp(target_y,min_y,max_y)-y,gain_y)};
 }
};
