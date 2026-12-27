#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <functional>
// Host input is sampled only by a selected mouse's DTR request.
class SioMouse {
public:
 bool selected=false;
 std::function<bool(int&,int&)> absolute_input;
 std::function<bool()> absolute_ready;
 void move(int x,int y,unsigned state){dx=std::clamp(dx+x,-32768,32767);dy=std::clamp(dy+y,-32768,32767);pending_buttons|=(state&3)&~buttons;buttons=state&3;if(state&4)tap_pending=true;}
 void release(){dx=dy=0;buttons=pending_buttons=delivered_buttons=0;tap_pending=tap_down=false;}
 void clear_packet(){arrived=consumed=0;next=never;}
 void request(std::uint64_t tick,std::uint64_t frame){
  if(!selected)return;
  int x=0,y=0;
  const bool absolute = absolute_input && absolute_input(x,y);
  if(absolute){dx=dy=0;}
  else {x=std::clamp(dx,-256,255);y=std::clamp(dy,-256,255);dx-=x;dy-=y;}
  const bool ready=!absolute||!absolute_ready||absolute_ready();
  unsigned packet_buttons=ready?(buttons|pending_buttons):(delivered_buttons&buttons);if(ready)pending_buttons=0;
  if(tap_down){tap_down=false;tap_pending=false;}
  else if(tap_pending && ready && x==0 && y==0){packet_buttons|=1;tap_down=true;}
  delivered_buttons=packet_buttons;
  packet={std::uint8_t(packet_buttons|(x>=128?0x10:x<-128?0x20:0)|(y>=128?0x40:y<-128?0x80:0)),std::uint8_t(x),std::uint8_t(y)};
  arrived=consumed=0;next=tick+frame;
 }
 void advance(std::uint64_t tick,std::uint64_t frame,bool enabled){
  if(!enabled)return;
  while(arrived<3 && next!=never && tick>=next){++arrived;next+=frame;if(arrived==3)next=never;}
 }
 bool due(std::uint64_t tick)const{return next!=never&&tick>=next;}
 bool ready()const{return consumed<arrived;}
 unsigned read(){return ready()?packet[consumed++]:0;}
private:
 static constexpr auto never=std::numeric_limits<std::uint64_t>::max();
 int dx=0,dy=0;unsigned buttons=0,pending_buttons=0,delivered_buttons=0,arrived=0,consumed=0;bool tap_pending=false,tap_down=false;
 std::array<std::uint8_t,3> packet{};std::uint64_t next=never;
};
