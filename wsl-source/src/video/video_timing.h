#pragma once
#include <cstdint>

struct VideoWindow {
    unsigned top, bottom, left, right;
};

class VideoTiming {
public:
    static constexpr unsigned scanlines = 448;
    static constexpr unsigned chars_per_line = 108;
    // 6 MHz reference ticks. The real-machine PIT test spans 299 frame
    // intervals: 108136 ticks matches its 274-count phase change at 31.25 kHz.
    static constexpr unsigned reference_frame_clocks = 108136;
    // The text CRTC counts from 34 lines before the picture: its usual window
    // (34 to 434) opens and closes together with graphics lines 0 to 400.
    static constexpr unsigned text_origin = 34;

    // 15kHz oscillator/counter profile. Frame/line periods checked with CRTPIT
    // on hardware; VRAM access-window width is a separate measurement.
    // 14.31818 MHz / (112 * 8 * 262); never fitted to the HBCHK LD/PUSH result.
    static constexpr unsigned virtual_frame_clocks = 6000000ULL * 1024 * 262 / 16000000;
    static constexpr unsigned low_frame_clocks = 98372;
    static constexpr VideoWindow startup_text_window(bool low)
    {
        return low ? VideoWindow{38, 238, 11, 91} : VideoWindow{34, 434, 9, 89};
    }
    explicit VideoTiming(unsigned frame_clocks, bool low = false, bool virtual16 = false) : frame_clocks(frame_clocks),
        line_count(low ? 262 : scanlines), line_chars(virtual16 ? 128 : low ? 112 : chars_per_line),
        text_offset(low ? 38 : text_origin) {}
    unsigned total_lines() const { return line_count; }

    bool starts_line(unsigned clock) const { return clock == 0 || clock == next_line; }

    void begin_line(unsigned clock, VideoWindow text, VideoWindow graphics)
    {
        if (clock == 0) line = 0;
        else ++line;

        line_start = clock;
        next_line = ((line + 1) * frame_clocks + line_count - 1) / line_count;
        // Hardware measurement: an equal start/end keeps F4h bit 0 low.
        const unsigned text_line = (line + text_offset) % line_count;
        if (text_line == text.bottom) text_vblank = true;
        else if (text_line == text.top) text_vblank = false;
        if (line == graphics.bottom) graphics_vblank = true;
        else if (line == graphics.top) graphics_vblank = false;
        text_active = range(text.left, text.right, 0, 6);
        graphics_active = range(graphics.left, graphics.right, 10, 4);
        update_graphics_access();
    }

    bool text_hblank(unsigned clock) const { return !text_active.contains(clock - line_start); }
    bool graphics_hblank(unsigned clock) const { return !graphics_active.contains(clock - line_start); }
    // HWINDOW hardware sweeps: memory access closes one character before the
    // E1h display-status edge. Keep the signal and the memory grant separate.
    bool graphics_memory_busy(unsigned clock) const { return graphics_access.contains(clock - line_start); }
    unsigned raster_x(unsigned clock) const
    {
        // The visible graphics origin is character clock 10. One character
        // clock covers eight pixels in the 640-pixel SDL output.
        const int x = int(std::uint64_t(clock) * line_count * line_chars * 8 / frame_clocks) -
            int(line * line_chars * 8) - 80;
        return x < 0 ? 0 : x > 640 ? 640 : unsigned(x);
    }
    bool text_vblank = true;
    bool graphics_vblank = true;
    unsigned line = 0;

    template<class Archive> void snapshot(Archive& a)
    {
        a(text_vblank, graphics_vblank, line, line_start, next_line,
            text_active.start, text_active.end, graphics_active.start, graphics_active.end);
        // Derived cache only: retain the existing state-file field layout.
        update_graphics_access();
    }

private:
    struct ActiveRange {
        int start = 0, end = 0;
        bool contains(int clock) const { return clock >= start && clock < end; }
    };

    ActiveRange range(unsigned left, unsigned right, unsigned origin, int end_offset) const
    {
        if (left >= right) return {};
        return {char_clock(left + origin) - 2, char_clock(right + origin) + end_offset};
    }

    int char_clock(unsigned index) const
    {
        const unsigned divisor = line_count * line_chars;
        // Keep the fractional character phase from the start of the frame.
        // Rounding a fresh relative offset on every line makes CPU WAIT edges
        // drift against the actual line boundary by a reference tick.
        const auto character = std::uint64_t(line) * line_chars + index;
        return int((character * frame_clocks + divisor - 1) / divisor) - int(line_start);
    }

    void update_graphics_access()
    {
        graphics_access = graphics_active;
        if (line_chars == 128) return; // No early close on the experimental 16 MHz profile.
        if (graphics_active.end <= graphics_active.start) return;
        const auto boundary = std::int64_t(line_start) + graphics_active.start + 2;
        if (boundary <= 0) return;
        const auto divisor = std::uint64_t(line_count) * line_chars;
        // Recover the character at the saved, rounded status edge. Each
        // character spans more than one reference tick in both CRT profiles.
        const auto character = std::uint64_t(boundary) * divisor / frame_clocks;
        if (!character) return;
        graphics_access.start = int(((character - 1) * frame_clocks + divisor - 1) / divisor)
            - int(line_start) - 2;
    }

    const unsigned frame_clocks;
    const unsigned line_count, line_chars, text_offset;
    unsigned line_start = 0;
    unsigned next_line = 0;
    ActiveRange text_active, graphics_active, graphics_access;
};
