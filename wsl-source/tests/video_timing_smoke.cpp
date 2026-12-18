#include "video/video_timing.h"
#include <stdexcept>
#include <iostream>
static void check(bool ok) { if (!ok) throw std::runtime_error("vertical blank mismatch"); }
int main() {
 for (unsigned clocks : {108108u, 72072u}) {
  for (auto window : {VideoWindow{34,434,0,640}, VideoWindow{34,34,0,640}, VideoWindow{434,434,0,640}}) {
   VideoTiming timing(clocks);
   for (unsigned frame=0;frame<3;++frame) {
    for(unsigned clock=0;clock<clocks;++clock) if(timing.starts_line(clock)) {
     timing.begin_line(clock,window,window);
     if(frame) {
      const bool blank=window.top==window.bottom || timing.line<window.top || timing.line>=window.bottom;
      check(timing.text_vblank==blank);
      check(timing.graphics_vblank==blank);
     }
    }
   }
  }
 }
 // A normal window must recover after the empty window.
 VideoTiming t(108108);
 for(unsigned f=0;f<4;++f) for(unsigned c=0;c<108108;++c) if(t.starts_line(c)) {
  VideoWindow w=f<2?VideoWindow{34,34,0,640}:VideoWindow{34,434,0,640};
  t.begin_line(c,w,w);
  if(f==3) check(t.text_vblank==(t.line<34 || t.line>=434));
 }
 std::cout<<"PASS: normal/equal windows, 6/4 MHz, recovery\n";
}
