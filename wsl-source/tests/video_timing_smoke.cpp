#include "video/video_timing.h"
#include <stdexcept>
#include <iostream>
static void check(bool ok) { if (!ok) throw std::runtime_error("vertical blank mismatch"); }
int main() {
 for (unsigned clocks : {108108u, 72072u, VideoTiming::reference_frame_clocks}) {
  for (auto window : {VideoWindow{34,434,0,640}, VideoWindow{34,34,0,640}, VideoWindow{434,434,0,640}}) {
   VideoTiming timing(clocks);
   for (unsigned frame=0;frame<3;++frame) {
    for(unsigned clock=0;clock<clocks;++clock) if(timing.starts_line(clock)) {
     timing.begin_line(clock,window,window);
     if(frame) {
      const auto blank=[&](unsigned line) {return window.top==window.bottom || line<window.top || line>=window.bottom;};
      check(timing.text_vblank==blank((timing.line+34)%448));
      check(timing.graphics_vblank==blank(timing.line));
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
  if(f==3) check(t.text_vblank==(t.line>=400));
 }
 // WAIT edges retain the sub-tick phase of the horizontal character clock.
 // At the measured period the first line's text end is offset 203, whereas
 // line 3's is 202. It must not be freshly rounded to 203 on every line.
 VideoTiming phase(VideoTiming::reference_frame_clocks);
 const unsigned starts[]={0,242,483,725,966,1207,1449,1690,1931};
 for(unsigned row=0;row<9;++row){
  check(phase.starts_line(starts[row]));
  phase.begin_line(starts[row],{34,434,8,88},{0,200,0,80});
  check(phase.line==row);
  if(row==0)check(!phase.text_hblank(starts[row]+202)&&phase.text_hblank(starts[row]+203));
  if(row==3)check(phase.text_hblank(starts[row]+202));
 }
 std::cout<<"PASS: normal/equal windows, 6/4 MHz, recovery, fractional WAIT phase\n";
}
