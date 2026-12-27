#include "video/text_frame.h"
#include <vector>
#include <stdexcept>
#include <iostream>

static void check(bool ok) { if (!ok) throw std::runtime_error("CRT text pixel mismatch"); }

int main()
{
    std::vector<std::uint8_t> text(0x1800), pcg(pcg_size), font(kanji_rom_size);
    std::vector<std::uint8_t> image(text_width * text_height * 3);
    // Different bytes on adjacent scanlines distinguish sampling from OR-ing
    // or compressing glyphs, and distinguish 8-line from 16-line addressing.
    for (unsigned i = 0; i < pcg.size(); ++i) pcg[i] = (i * 73u + i / 8u * 29u) & 255;
    for (unsigned i = 0; i < 0x800; ++i) {
        text[i] = (i * 3 + 7) & 255;
        text[0x800 + i] = 7; // White from PCG bank 0, opaque black background.
    }
    unsigned cases = 0;
    for (bool low : {false, true}) for (bool short_font : {false, true})
    for (unsigned columns : {40u, 80u}) for (bool twenty : {false, true})
    for (unsigned origin : {0u, 0x7f0u}) for (unsigned scroll : {0u, 2u, 14u, 18u}) {
        std::fill(image.begin(), image.end(), 0xcc);
        render_text(text.data(), font.data(), image.data(), origin, pcg.data(), short_font,
            columns, scroll, twenty, {}, 4, false);
        const auto unfiltered = image;
        apply_crt_scanlines(image.data(), low);
        if (!low) check(image == unfiltered);
        for (unsigned y = 0; y < text_height; ++y) {
            const unsigned sampled_y = low ? y & ~1u : y;
            const int source = int(sampled_y + scroll) - (twenty ? 2 : 0);
            const unsigned pitch = twenty ? 20 : 16;
            for (unsigned x = 0; x < text_width; ++x) {
                unsigned pattern = 0;
                if (source >= 0 && unsigned(source) % pitch < 16) {
                    const auto cell = (origin + unsigned(source) / pitch * columns + x / (640 / columns)) & 0x7ff;
                    const auto code = text[cell];
                    const auto scan = unsigned(source) % pitch;
                    const auto index = short_font ? code * 8 + scan / 2 : (code & 0xfe) * 8 + scan;
                    pattern = pcg[index];
                }
                const unsigned bit = 7 - (x / (80 / columns) % 8);
                const auto expected = pattern & (1u << bit) ? 255 : 0;
                const auto at = (y * text_width + x) * 3;
                check(image[at] == expected && image[at + 1] == expected && image[at + 2] == expected);
            }
        }
        ++cases;
    }
    // A clipped/wrapped display window keeps black outside it in both CRTs.
    for (bool low : {false, true}) {
        const TextDisplayWindow window{320, 80, 64, 576};
        render_text(text.data(), font.data(), image.data(), 0, pcg.data(), true,
            80, 0, false, window);
        apply_crt_scanlines(image.data(), low);
        for (unsigned y = 0; y < 400; ++y) for (unsigned x = 0; x < 640; ++x)
            if ((y >= 80 && y < 320) || x < 64 || x >= 576) {
                const auto at = (y * 640 + x) * 3;
                check(!image[at] && !image[at + 1] && !image[at + 2]);
            }
    }
    // A 16-line character can be assembled by software from two 8-line
    // TVRAM cells. Do not mistake that layout for a 16-line hardware cell.
    std::fill(text.begin(), text.end(), 0);
    std::fill(pcg.begin(), pcg.end(), 0);
    text[0] = 2; text[80] = 3;
    text[0x800] = text[0x850] = 7;
    const std::array<std::uint8_t, 16> glyph{
        0x7e,0x81,0x99,0xa5,0x81,0xbd,0x81,0x81,
        0x81,0xbd,0x81,0xa5,0x99,0x81,0x7e,0x00};
    std::copy(glyph.begin(), glyph.end(), pcg.begin()+16);
    render_text(text.data(), font.data(), image.data(), 0, pcg.data(), true);
    apply_crt_scanlines(image.data(), true);
    for (unsigned y=0;y<32;++y) for(unsigned x=0;x<8;++x) {
        const auto expected = glyph[y/2] & (0x80 >> x) ? 255 : 0;
        const auto at=(y*640+x)*3;
        check(image[at]==expected && image[at+1]==expected && image[at+2]==expected);
    }
    std::cout << "PASS: " << cases << " CRT/font/column/row/origin/scroll pixel cases and clipping\n";
}
