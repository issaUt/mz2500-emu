#include "video/video_timing.h"
#include "devices/boot_audio.h"
#include "core/state_archive.h"
#include <stdexcept>
#include <iostream>
static void check(bool value) { if (!value) throw std::runtime_error("CRT profile mismatch"); }
int main() {
    for (unsigned boot=0;boot<3;++boot) {
        BootAudio audio(false);audio.set_boot_mode(boot);audio.write(0,15);
        audio.set_crt_15khz(false);const auto high=audio.read(1);
        audio.set_crt_15khz(true);const auto low=audio.read(1);
        check((high^low)==0x40 && (low&0x40));
        audio.set_crt_15khz(false);check(audio.read(1)==high);
    }
    for (bool low:{false,true}) {
        const unsigned clocks=low?VideoTiming::low_frame_clocks:VideoTiming::reference_frame_clocks;
        const unsigned lines=low?262:448, origin=low?38:34, height=low?200:400;
        VideoTiming timing(clocks,low);
        VideoTiming edge(clocks,low);
        edge.begin_line(0,{origin,origin+height,low?11u:9u,low?91u:89u},{0,height,0,80});
        const unsigned access_start=low?29:19, status_start=low?32:21, end=low?306:206;
        check(!edge.graphics_memory_busy(access_start-1));
        check(edge.graphics_memory_busy(access_start));
        check(edge.graphics_hblank(status_start-1) && !edge.graphics_hblank(status_start));
        check(edge.graphics_memory_busy(end-1) && !edge.graphics_memory_busy(end));
        check(edge.graphics_hblank(end));
        std::vector<std::uint8_t> bytes;
        StateArchive save(bytes,false);edge.snapshot(save);
        check(bytes.size()==2+7*sizeof(unsigned));
        VideoTiming restored(clocks,low);
        restored.begin_line(0,{origin,origin+height,0,0},{0,height,0,0});
        StateArchive load(bytes,true);restored.snapshot(load);
        check(load.complete());
        for(unsigned c=0;c<400;++c){
            check(restored.graphics_hblank(c)==edge.graphics_hblank(c));
            check(restored.graphics_memory_busy(c)==edge.graphics_memory_busy(c));
        }
        check(timing.total_lines()==lines);
        unsigned blank_ticks=0;
        for (unsigned frame=0;frame<3;++frame) {
            unsigned visited=0;
            for(unsigned c=0;c<clocks;++c) {
                if(timing.starts_line(c)) {
                    timing.begin_line(c,{origin,origin+height,low?11u:9u,low?91u:89u},{0,height,0,80});
                    check(timing.line==visited++);
                    if(frame) check(timing.text_vblank==(timing.line>=height) && timing.graphics_vblank==(timing.line>=height));
                }
                if(frame==2 && timing.line==0 && timing.graphics_hblank(c)) ++blank_ticks;
            }
            check(visited==lines);
        }
        // Independent broad bounds: do not fit an instruction-based estimator.
        check(low ? blank_ticks>90 && blank_ticks<120 : blank_ticks>45 && blank_ticks<70);
        // A real IPL waits for a vertical edge before programming its CRTC.
        // In 15kHz mode a 434-line startup end is unreachable and never blanks.
        VideoTiming startup(clocks, low);
        unsigned falling = 0, rising = 0;
        bool previous = startup.text_vblank;
        for (unsigned c = 0; c < clocks * 3; ++c) {
            const unsigned phase = c % clocks;
            if (!startup.starts_line(phase)) continue;
            startup.begin_line(phase, VideoTiming::startup_text_window(low), {0,height,0,80});
            if (startup.text_vblank != previous) {
                if (startup.text_vblank) ++rising; else ++falling;
                previous = startup.text_vblank;
            }
        }
        check(falling == 3 && rising == 3);
    }
    std::cout<<"PASS: CRT switch bit, boot-mode preservation, physical line count, blank windows\n";
}
