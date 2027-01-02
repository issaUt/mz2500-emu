#pragma once

#include "video/text_frame.h"
#include "video/video_timing.h"
#include <array>

class GraphicsFrame {
public:
    explicit GraphicsFrame(bool expansion_installed = true) : expansion_installed(expansion_installed)
    {
        for (unsigned i = 0; i < palette4096.size(); ++i) palette4096[i] = color16(i);
    }

    void select(std::uint8_t value) { selected = value; }
    bool register_affects_display(std::uint8_t value) const
    {
        const auto index = selected & 31;
        return index == 5 ? (value & 0xc0) == 0x80 :
            index >= 8 && index <= 24 && (value != regs[index] ||
                ((index == 8 || index == 10) && regs[index + 1]));
    }

    unsigned raster_row_height() const
    {
        const auto mode = regs[14];
        return mode == 3 || mode == 0x93 || (mode & 0x7f) == 0x19 ? 1 : 2;
    }
    void write_register(std::uint8_t value)
    {
        const unsigned index = selected & 31;
        // Rows counted in another scan mode do not match the new geometry.
        if (index == 14 && value != regs[14]) tracked_rows = 0;
        regs[index] = value;
        if (index == 8 || index == 10) regs[index + 1] = 0;
        // A match prepared before the row clears its counter in begin_row.
        // A match changed during the row combines SAD2 with that row's
        // original counter. Recombine from the original value on each byte
        // write: intermediate SAD2 values must not accumulate extra bits.
        if (index >= 20 && index <= 23 && tracked_rows) {
            const auto row = tracked_rows - 1;
            if (reg16(22, 1) == row) {
                row_source[row] = row_base[row] | reg16(20, 0x7f);
                fixed_region = true;
                row_fixed[row] = true;
            }
        }
        if (index == 5 && (value & 0xc0) == 0x80) {
            const auto mode = regs[14];
            const unsigned size = mode == 3 || (mode & 4) ? 0x4000 : 0x8000;
            const unsigned start = size == 0x4000 && (mode & 0x80) ? 0x4000 : 0;
            for (unsigned plane = 0; plane < 4; ++plane) {
                if (value & (1u << plane)) std::fill_n(planes[plane].data() + start, size, 0);
            }
            clearing = true;
        }
        if (selected & 0x80) selected = (selected & 0xfc) | ((selected + 1) & 3);
    }

    // The row address is a counter. The controller loads it from SAD0 once, at
    // the top of the picture, and from SAD2 on the row that equals SLN1; on any
    // other row it adds one stride. The address stays put while the row is
    // displayed, so a program may prepare SAD2 and SLN1 for the next row early.
    // Call at the start of every displayed row, in order.
    void begin_row(unsigned y)
    {
        if (y >= row_source.size() || (y && y != tracked_rows)) return;
        if (y == 0) fixed_region = false;
        if (y == reg16(22, 1)) fixed_region = true;
        row_fixed[y] = fixed_region;
        const auto wrap = reg16(18, 0x7f);
        row_source[y] = y == reg16(22, 1) ? reg16(20, 0x7f) :
            y == 0 ? reg16(16, 0x7f) : advance_address(row_source[y - 1], bytes_per_row(), wrap);
        row_base[y] = y == reg16(22, 1) ? 0 : row_source[y];
        tracked_rows = y + 1;
    }

    void complete_clear() { clearing = false; }
    VideoWindow display_window() const
    {
        return {reg16(8, 1), reg16(10, 1), unsigned(regs[12] & 0x7f), unsigned(regs[13] & 0x7f)};
    }
    void set_palette(unsigned index, std::uint8_t value) { palette[index] = value & 31; }
    void set_plane_mask(std::uint8_t value) { plane_mask = (value & 7) | ((value & 1) << 3); }
    std::uint8_t compatibility_byte(unsigned bank, unsigned offset) const
    {
        return planes[bank][offset];
    }
    void write_compatibility_byte(unsigned bank, unsigned offset, std::uint8_t value)
    {
        planes[bank][offset] = value;
    }
    void set_g16(bool enabled) { g16 = enabled; }
    void set_color_control(std::uint8_t value) { color_control = value & 63; }
    void set_border_low(std::uint8_t value) { border_low = value; }
    void set_border_high(std::uint8_t value) { border_high = value & 1; }
    void write_expanded_palette(unsigned address, std::uint8_t value)
    {
        auto& color = palette4096[(address >> 9) & 15];
        if (address & 0x100) {
            color[1] = (value & 15) << 4;
        } else {
            color[0] = value & 0xf0;
            color[2] = (value & 15) << 4;
        }
    }

    bool uses_expanded_palette(bool selected) const
    {
        const auto mode = regs[14] & 0x7f;
        return selected && mode != 0x19 && mode != 0x1d;
    }

    TextPalette expanded_text_palette() const
    {
        TextPalette result{};
        for (unsigned i = 1; i < result.size(); ++i) {
            // PAL8D1: text uses the upper DAC entries independently of graphics remapping.
            result[i] = palette4096[(i + 8) & plane_mask];
        }
        return result;
    }
    bool has_text_priority() const
    {
        return std::any_of(palette.begin(), palette.end(), [](auto entry) { return entry & 16; });
    }

    std::uint8_t read_port(unsigned port, bool blank) const
    {
        if (port == 0xbc && (regs[7] & 0x10)) return compare_latch();
        if (port == 0xbd && (regs[7] & 0x10)) return (blank ? 0 : 0x80) | clearing;
        return latch[port - 0xbc];
    }

    bool debug_expanded() const { return expansion_installed; }

    int debug_read(unsigned page, unsigned offset) const
    {
        const auto [base, count] = memory_planes(page, offset);
        if (!count) return -1;
        if (page < 0x30) return planes[base][offset];
        if (!(regs[7] & 0x10)) return planes[base + (regs[7] & (count - 1))][offset];
        unsigned result = 0xff;
        for (unsigned i = 0; i < 4; ++i) {
            const unsigned bits = i < count ? planes[base + i][offset] : 0;
            result &= regs[7] & (1u << i) ? bits : ~bits;
        }
        return result;
    }

    bool debug_write(unsigned page, unsigned offset, int value)
    {
        if (page >= 0x30) return false;
        const auto [base, count] = memory_planes(page, offset);
        if (!count) return false;
        if (value >= 0) planes[base][offset] = static_cast<std::uint8_t>(value);
        return true;
    }

    std::uint8_t read(unsigned page, unsigned offset)
    {
        const auto [base, count] = memory_planes(page, offset);
        if (page < 0x30) return count ? planes[base][offset] : 0xff;
        latch.fill(0);
        if (!count) return 0xff;
        for (unsigned i = 0; i < count; ++i) latch[i] = planes[base + i][offset];
        return regs[7] & 0x10 ? compare_latch() : latch[regs[7] & (count - 1)];
    }

    void write(unsigned page, unsigned offset, std::uint8_t value)
    {
        const auto [base, count] = memory_planes(page, offset);
        if (page < 0x30) {
            if (count) planes[base][offset] = value;
            return;
        }
        const auto operation = regs[5] & 0xc0;
        if (operation > 0x40) return;
        const unsigned mask = operation == 0x40 ? value : regs[6];
        for (unsigned i = 0; i < count; ++i) {
            if (!(regs[5] & (1u << i))) continue;
            auto& dest = planes[base + i][offset];
            dest = (dest & ~mask) | ((regs[4] & (1u << i)) ? value & regs[i] & mask : 0);
        }
    }

    bool render(std::uint8_t* rgb, std::uint8_t* priority = nullptr, bool expanded_palette = false,
        unsigned from_y = 0, unsigned to_y = text_height) const
    {
        const auto mode = regs[14] & 0x7f;
        const bool layout256 = mode == 0x1d || mode == 0x19;
        // Text CRTC G16 selects the colour mixer independently of the
        // graphics CRTC's scan geometry and VRAM address sequence.
        const bool color256 = layout256 && !g16;
        const bool color4 = regs[14] == 3;
        const bool full16 = regs[14] == 0x93;
        const bool wide = color4 || full16 || mode == 0x17;
        const bool two_pages = mode == 0x14 || mode == 0x15;
        const bool active = (layout256 || wide || two_pages) && regs[24] != 0;
        const auto border_code = palette[border_index()] & 15;
        const auto border = color256 ? TextRgb{
            (border_low & 0x38) << 2u, ((border_low & 0xc0) >> 1u) | (border_high << 7u),
            (border_low & 7) << 5u} : expanded_palette ? palette4096[border_code] : color16(border_code);
        const bool colored_border = border[0] || border[1] || border[2];
        if (!active && !colored_border) return false;
        const auto first_pixel = from_y * text_width;
        const auto end_pixel = to_y * text_width;
        if (colored_border) {
            for (unsigned offset = first_pixel * 3; offset < end_pixel * 3; offset += 3) {
                std::copy(border.begin(), border.end(), rgb + offset);
            }
        } else {
            std::fill_n(rgb + first_pixel * 3, (end_pixel - first_pixel) * 3, 0);
        }
        if (priority) std::fill_n(priority + first_pixel, end_pixel - first_pixel, 0);
        if (!active) return true;
        const unsigned display_mask = color256 ? regs[24] & (plane_mask | (plane_mask << 4)) :
            full16 ? 15 : regs[24];
        const unsigned pixel_width = wide ? 1 : 2;
        const unsigned pixel_height = raster_row_height();
        const auto top = reg16(8, 1);
        const auto bottom = reg16(10, 1);
        const unsigned start_y = top <= bottom ? top : 0;
        const unsigned end_y = top <= bottom ? bottom : text_height / pixel_height;
        const unsigned left = regs[12] & 0x7f;
        const unsigned right = regs[13] & 0x7f;
        const unsigned start_x = left <= right && left < 80 ? left * 8 : 0;
        const unsigned end_x = left <= right && right < 80 ? right * 8 : text_width;
        const unsigned background_bank = full16 ? 0 : (regs[14] & 0x80) << 7;
        const unsigned split = reg16(22, 1);
        const unsigned wrap = reg16(18, 0x7f);
        const unsigned row_bytes = text_width / (8 * pixel_width);
        const unsigned first_y = from_y / pixel_height;
        unsigned source = first_y < split
            ? advance_address(reg16(16, 0x7f), first_y * row_bytes, wrap)
            : advance_address(reg16(20, 0x7f), (first_y - split) * row_bytes, wrap);
        for (unsigned y = first_y; y * pixel_height < to_y; ++y) {
            if (y < tracked_rows) source = row_source[y];
            else if (y == split) source = reg16(20, 0x7f);
            // In the two-page mode only Page0/2 has dot scrolling. Once the
            // fixed region has begun, moving SLN1 ahead of the beam does not
            // turn that scroll back on (real-machine RFGATE measurement).
            const bool scrollable = two_pages && y < tracked_rows ? !row_fixed[y] : y < split;
            const unsigned fine = scrollable ? regs[15] & 7 : 0;
            const unsigned shift = two_pages ? 0 : fine * pixel_width;
            unsigned previous_address = 0;
            for (unsigned x = 0; x < row_bytes; ++x) {
                const unsigned address = source | background_bank;
                source = source == wrap ? 0 : (source + 1) & 0x7fff;
                if (y < start_y || y >= end_y) continue;
                for (unsigned pixel = 0; pixel < 8; ++pixel) {
                    const unsigned dest = (x * 8 + pixel) * pixel_width + shift;
                    if (dest < start_x || dest >= end_x) continue;
                    const unsigned bit = 1u << pixel;
                    unsigned first;
                    if (two_pages) {
                        // Fine scrolling shifts pages 0 and 2. Both pages
                        // still share the coarse SAD address sequence.
                        const bool crosses_byte = pixel < fine;
                        first = crosses_byte && x == 0 ? 0 : color_index(
                            crosses_byte ? previous_address : address,
                            1u << ((pixel + 8 - fine) & 7), display_mask & 15);
                    } else if (color4) {
                        first = color_index(address & 0x3fff, bit, display_mask & 3, address & 0x4000 ? 2 : 0);
                    } else {
                        first = color_index(address, bit, display_mask & 15);
                    }
                    const auto second = two_pages || color256
                        ? color_index(address ^ 0x2000, bit, display_mask >> 4) : 0;
                    const auto index = mode == 0x14 ? (second ? second : first) : (first ? first : second);
                    const auto palette_entry = palette[color256 ? first : index];
                    const auto mapped = palette_entry & 15;
                    const auto color = (mapped ? mapped : border_index()) & plane_mask;
                    // In 256-color mode the palette register replaces the high nibble.
                    const auto code256 = (mapped << 4) | second;
                    const auto components = !color256 ? (expanded_palette ? palette4096[color] : color16(color)) : code256 ? TextRgb{
                        component256(code256, 1), component256(code256, 2), component256(code256, 0)} : border;
                    const auto output_y = pixel_height * y;
                    for (unsigned row = std::max(from_y, output_y);
                         row < std::min(to_y, output_y + pixel_height); ++row) {
                        const auto offset = row * text_width + dest;
                        auto* out = rgb + offset * 3;
                        if (priority && (palette_entry & 16)) {
                            std::fill_n(priority + offset, pixel_width, 1);
                        }
                        for (unsigned dx = 0; dx < pixel_width; ++dx) {
                            for (auto component : components) *out++ = component;
                        }
                    }
                }
                previous_address = address;
            }
        }
        return true;
    }

    unsigned debug_page_count() const
    {
        const unsigned mode = regs[14] & 0x7f;
        if (mode == 0x14 || mode == 0x15) return expansion_installed ? 4 : 2;
        if (mode == 0x17 || mode == 0x1d || mode == 0x19) return expansion_installed ? 2 : 1;
        return regs[14] == 3 || regs[14] == 0x93 ? 1 : 0;
    }

    void debug_render_page(std::uint8_t* rgb, unsigned page, bool expanded_palette) const
    {
        if (page >= debug_page_count()) return;
        const unsigned mode = regs[14] & 0x7f;
        const bool four = regs[14] == 3;
        const bool paired = mode == 0x1d || mode == 0x19;
        const bool color256 = paired && !g16;
        const bool narrow = paired || mode == 0x14 || mode == 0x15;
        const unsigned xscale = narrow ? 2 : 1;
        const unsigned yscale = raster_row_height();
        const unsigned stride = text_width / (xscale * 8);
        const unsigned base = four ? 0 : page * (mode == 0x14 || mode == 0x15 ? 0x2000 : 0x4000);
        for (unsigned y = 0; y < text_height / yscale; ++y) {
            for (unsigned x = 0; x < text_width / xscale; ++x) {
                const auto index = base + y * stride + x / 8;
                const unsigned bit = 1u << (x & 7);
                const auto low = four ? color_index(index & 0x3fff, bit, 3, index & 0x4000 ? 2 : 0) : color_index(index, bit, 15);
                const auto mapped = palette[low] & 15;
                TextRgb color;
                if (color256) {
                    const unsigned code = (mapped << 4) | color_index(index ^ 0x2000, bit, 15);
                    color = {component256(code, 1), component256(code, 2), component256(code, 0)};
                } else {
                    color = expanded_palette ? palette4096[mapped] : color16(mapped);
                }
                for (unsigned dy = 0; dy < yscale; ++dy)
                    for (unsigned dx = 0; dx < xscale; ++dx) {
                        auto* out = rgb + ((y * yscale + dy) * text_width + x * xscale + dx) * 3;
                        for (auto component : color) *out++ = component;
                    }
            }
        }
    }

    template<class Archive> void snapshot(Archive& a)
    {
        a(planes, regs, palette, palette4096, latch, selected, plane_mask, color_control,
            border_low, border_high, g16, clearing);
        // States are taken between pictures: the next one counts afresh.
        tracked_rows = 0;
        fixed_region = false;
    }

private:
    struct PlaneRange { unsigned base, count; };

    static unsigned advance_address(unsigned start, unsigned bytes, unsigned wrap)
    {
        const unsigned to_zero = start <= wrap ? wrap - start + 1 : 0x8000 - start;
        return bytes < to_zero ? start + bytes : (bytes - to_zero) % (wrap + 1);
    }

    unsigned bytes_per_row() const
    {
        const bool wide = regs[14] == 3 || regs[14] == 0x93 || (regs[14] & 0x7f) == 0x17;
        return wide ? text_width / 8 : text_width / 16;
    }

    PlaneRange memory_planes(unsigned page, unsigned& offset) const
    {
        if (page >= 0x30) {
            offset += (page & 3) * 0x2000;
            if (regs[14] != 3) return {0, expansion_installed || offset < 0x4000 ? 4u : 0u};
            const unsigned base = offset & 0x4000 ? 2u : 0u;
            offset &= 0x3fff;
            return {base, 2};
        }
        offset += (page & 1) * 0x2000;
        if (regs[14] == 3) {
            if (page & 4) return {0, 0};
            return {((page & 8) >> 2) | ((page & 2) >> 1), 1};
        }
        if (page & 8) {
            if (!expansion_installed) return {0, 0};
            offset += 0x4000;
        }
        return {(page & 6) >> 1, 1};
    }

    std::uint8_t compare_latch() const
    {
        unsigned result = 0xff;
        for (unsigned i = 0; i < 4; ++i) result &= regs[7] & (1u << i) ? latch[i] : ~latch[i];
        return result;
    }

    unsigned reg16(unsigned index, unsigned high_mask) const
    {
        return regs[index] | ((regs[index + 1] & high_mask) << 8);
    }

    unsigned color_index(unsigned address, unsigned bit, unsigned mask, unsigned base = 0) const
    {
        unsigned color = 0;
        for (unsigned i = 0; mask; ++i, mask >>= 1) {
            if ((mask & 1) && (planes[base + i][address] & bit)) color |= 1u << i;
        }
        return color;
    }

    static unsigned component(unsigned color, unsigned bit)
    {
        if (color == 8) return 152;
        return color & bit ? (color & 8 ? 255 : 127) : 0;
    }

    static std::array<unsigned, 3> color16(unsigned color)
    {
        return {component(color, 2), component(color, 4), component(color, 1)};
    }

    unsigned border_index() const
    {
        return ((border_low & 4) >> 2) | ((border_low & 0x20) >> 4) |
            (border_high << 2) | ((border_low & 1) << 3);
    }

    unsigned component256(unsigned color, unsigned channel) const
    {
        const auto control = (color_control >> (2 * channel)) & 3;
        const unsigned low = control == 0 ? color >> 7 : control == 1 ? (color >> 3) & 1 : control == 2;
        const unsigned level = (((color >> (4 + channel)) & 1) << 2) |
            (((color >> channel) & 1) << 1) | low;
        return (level << 5) | (level << 2) | (level >> 1);
    }

    std::array<std::array<std::uint8_t, 0x8000>, 4> planes{};
    std::array<std::uint8_t, 32> regs{255, 255, 255, 255, 0, 0, 255, 0, 0, 0, 144, 1, 0, 80};
    std::array<std::uint8_t, 16> palette{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    std::array<TextRgb, 16> palette4096{};
    std::array<std::uint8_t, 4> latch{};
    std::uint8_t selected = 0x80;
    unsigned plane_mask = 15;
    unsigned color_control = 0;
    unsigned border_low = 0;
    unsigned border_high = 0;
    bool g16 = false;
    bool clearing = false;
    std::array<unsigned, text_height> row_source{};
    std::array<unsigned, text_height> row_base{};
    std::array<bool, text_height> row_fixed{};
    bool fixed_region = false;
    unsigned tracked_rows = 0;
    const bool expansion_installed;
};
