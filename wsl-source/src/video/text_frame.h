#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

inline constexpr unsigned text_width = 640;
inline constexpr unsigned text_height = 400;
inline constexpr unsigned text_font_size = 0x8000;
inline constexpr unsigned kanji_rom_size = 0x40000;
inline constexpr unsigned pcg_bank_size = 0x800;
inline constexpr unsigned pcg_size = 4 * pcg_bank_size;
using TextRgb = std::array<unsigned, 3>;
using TextPalette = std::array<TextRgb, 8>;

// The host surface is always 400 rows. A 200-line CRT samples its even rows;
// duplicate those samples only after text/graphics/raster composition is done.
inline void apply_crt_scanlines(std::uint8_t* pixels, bool crt_15khz)
{
    if (!crt_15khz) return;
    for (unsigned y = 0; y < text_height; y += 2)
        std::copy_n(pixels + y * text_width * 3, text_width * 3,
            pixels + (y + 1) * text_width * 3);
}

struct TextDisplayWindow {
    int start = 0;
    int end = text_height;
    int left = 0;
    int right = text_width;

    bool contains(int y) const
    {
        return start <= end ? y >= start && y < end : y >= start || y < end;
    }

    bool contains_x(int x) const
    {
        return left <= right ? x >= left && x < right : x >= left || x < right;
    }
};

struct TextCellScanline {
    unsigned blue = 0;
    unsigned red = 0;
    unsigned green = 0;
    unsigned black = 0;

    unsigned pixel(unsigned mask) const
    {
        return unsigned((blue & mask) != 0) | (unsigned((red & mask) != 0) << 1) |
            (unsigned((green & mask) != 0) << 2);
    }
};

inline TextCellScanline read_text_cell(const std::uint8_t* text, const std::uint8_t* font,
    const std::uint8_t* pcg, unsigned cell, unsigned scanline, bool short_font, bool blink)
{
    const auto attr = text[0x800 + cell];
    const auto character = text[cell];
    const auto high = text[0x1000 + cell];
    unsigned pattern = 0;
    if (!pcg) {
        // Legacy TVRAM snapshots do not contain PCG or CRTC state.
        const auto code = (character >> 2) | ((high & 3) << 6);
        if (code >= 0x20 && code <= 0x7e) pattern = font[0x6000 + code * 32 + scanline];
        return {attr & 1 ? pattern : 0, attr & 2 ? pattern : 0, attr & 4 ? pattern : 0};
    }
    const auto index = short_font ? character * 8 + scanline / 2 : (character & 0xfe) * 8 + scanline;
    const auto invert = attr & 0x40 ? 0xffu : 0;
    const bool hidden = blink && (attr & 0x80);
    if (attr & 8) {
        if (hidden) return {invert, invert, invert};
        return {pcg[pcg_bank_size + index] ^ invert, pcg[2 * pcg_bank_size + index] ^ invert,
            pcg[3 * pcg_bank_size + index] ^ invert};
    }
    const auto bank = (attr >> 4) & 3;
    if (!hidden) {
        if (bank == 0 && (high & 0x80)) {
            const auto rom_offset = (high & 0x40 ? 0x20000 : 0) + ((high & 0x3f) << 11);
            pattern = font[rom_offset + index];
        } else {
            pattern = pcg[bank * pcg_bank_size + index];
        }
    }
    pattern ^= invert;
    return {attr & 1 ? pattern : 0, attr & 2 ? pattern : 0, attr & 4 ? pattern : 0,
        (attr & 7) == 0 ? pattern : 0};
}

inline void render_text(const std::uint8_t* text, const std::uint8_t* font, std::uint8_t* rgb,
    unsigned origin = 0, const std::uint8_t* pcg = nullptr, bool short_font = false,
    unsigned columns = 80, unsigned vertical_scroll = 0, bool twenty_rows = false,
    TextDisplayWindow display = {}, unsigned text_mode = 4, bool blink = false, bool composite = false,
    const std::uint8_t* graphics_priority = nullptr, const TextPalette* text_palette = nullptr,
    unsigned from_y = 0, unsigned to_y = text_height)
{
    constexpr unsigned plane_size = 0x800;
    constexpr unsigned glyph_height = 16;
    const unsigned pixel_width = text_width / (columns * 8);
    const auto screen_mode = columns == 40 ? text_mode & 0x0c : 4;
    const bool color64 = screen_mode == 0;
    const bool two_pages = color64 || screen_mode == 0x0c;
    if (screen_mode == 8) origin += 0x400;
    const int row_pitch = twenty_rows ? 20 : glyph_height;
    const int first_line = twenty_rows ? 2 : 0;
    const auto* const frame = rgb;
    rgb += from_y * text_width * 3;
    const bool horizontally_clipped = display.left != 0 || display.right != text_width;
    for (unsigned y = from_y; y < to_y; ++y) {
        const int source_y = int(y) + int(vertical_scroll) - first_line;
        if (display.left == display.right || !display.contains(y) || source_y < 0 ||
            source_y % row_pitch >= int(glyph_height)) {
            if (!composite) std::fill_n(rgb, text_width * 3, 0);
            rgb += text_width * 3;
            continue;
        }
        const auto row = unsigned(source_y / row_pitch);
        const auto scanline = unsigned(source_y % row_pitch);
        for (unsigned column = 0; column < columns; ++column) {
            const auto cell = (origin + row * columns + column) & (plane_size - 1);
            const auto first = read_text_cell(text, font, pcg, cell, scanline, short_font, blink);
            const auto second = two_pages ? read_text_cell(text, font, pcg, (cell + 0x400) & (plane_size - 1),
                scanline, short_font, blink) : TextCellScanline{};
            const auto black = color64 ? first.black & second.black : first.black | second.black;
            for (unsigned mask = 0x80; mask; mask >>= 1) {
                const auto top = first.pixel(mask);
                const auto bottom = second.pixel(mask);
                const auto pixel = top ? top : bottom;
                if (composite && !pixel && !(text_mode & 2) && !(black & mask)) {
                    rgb += pixel_width * 3;
                    continue;
                }
                const auto channel = [&](unsigned bit) {
                    if (!color64) return pixel & bit ? 255u : 0u;
                    // The two pages form the top two bits of each 3-bit DAC channel.
                    const auto intensity = (top & bit ? 4u : 0u) | (bottom & bit ? 2u : 0u);
                    return (intensity << 5) | (intensity << 2) | (intensity >> 1);
                };
                const auto components = text_palette && !color64 ? (*text_palette)[pixel] :
                    TextRgb{channel(2), channel(4), channel(1)};
                for (unsigned x = 0; x < pixel_width; ++x) {
                    if (horizontally_clipped && !display.contains_x((rgb - frame) / 3 % text_width)) {
                        if (!composite) std::fill_n(rgb, 3, 0);
                        rgb += 3;
                        continue;
                    }
                    if (graphics_priority && graphics_priority[(rgb - frame) / 3]) {
                        rgb += 3;
                        continue;
                    }
                    for (auto component : components) *rgb++ = component;
                }
            }
        }
    }
}
