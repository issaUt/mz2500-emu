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

    explicit VideoTiming(unsigned frame_clocks) : frame_clocks(frame_clocks) {}

    bool starts_line(unsigned clock) const { return clock == 0 || clock == next_line; }

    void begin_line(unsigned clock, VideoWindow text, VideoWindow graphics)
    {
        if (clock == 0) line = 0;
        else ++line;

        line_start = clock;
        next_line = ((line + 1) * frame_clocks + scanlines - 1) / scanlines;
        // Hardware measurement: an equal start/end keeps F4h bit 0 low.
        const unsigned text_line = (line + text_origin) % scanlines;
        if (text_line == text.bottom) text_vblank = true;
        else if (text_line == text.top) text_vblank = false;
        if (line == graphics.bottom) graphics_vblank = true;
        else if (line == graphics.top) graphics_vblank = false;
        text_active = range(text.left, text.right, 0, 6);
        graphics_active = range(graphics.left, graphics.right, 10, 4);
    }

    bool text_hblank(unsigned clock) const { return !text_active.contains(clock - line_start); }
    bool graphics_hblank(unsigned clock) const { return !graphics_active.contains(clock - line_start); }
    unsigned raster_x(unsigned clock) const
    {
        // The visible graphics origin is character clock 10. One character
        // clock covers eight pixels in the 640-pixel SDL output.
        const int x = int(std::uint64_t(clock) * scanlines * chars_per_line * 8 / frame_clocks) -
            int(line * chars_per_line * 8) - 80;
        return x < 0 ? 0 : x > 640 ? 640 : unsigned(x);
    }
    bool text_vblank = true;
    bool graphics_vblank = true;
    unsigned line = 0;

    template<class Archive> void snapshot(Archive& a)
    {
        a(text_vblank, graphics_vblank, line, line_start, next_line,
            text_active.start, text_active.end, graphics_active.start, graphics_active.end);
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
        constexpr unsigned divisor = scanlines * chars_per_line;
        // Keep the fractional character phase from the start of the frame.
        // Rounding a fresh relative offset on every line makes CPU WAIT edges
        // drift against the actual line boundary by a reference tick.
        const auto character = std::uint64_t(line) * chars_per_line + index;
        return int((character * frame_clocks + divisor - 1) / divisor) - int(line_start);
    }

    const unsigned frame_clocks;
    unsigned line_start = 0;
    unsigned next_line = 0;
    ActiveRange text_active, graphics_active;
};
