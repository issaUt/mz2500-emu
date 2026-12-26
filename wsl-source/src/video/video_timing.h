#pragma once

struct VideoWindow {
    unsigned top, bottom, left, right;
};

class VideoTiming {
public:
    static constexpr unsigned scanlines = 448;
    static constexpr unsigned chars_per_line = 108;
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
        next_line = (line + 1) * frame_clocks / scanlines;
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
        const int x = int((clock - line_start) * scanlines * chars_per_line * 8 / frame_clocks) - 80;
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
        return (index * frame_clocks + divisor / 2) / divisor;
    }

    const unsigned frame_clocks;
    unsigned line_start = 0;
    unsigned next_line = 0;
    ActiveRange text_active, graphics_active;
};
