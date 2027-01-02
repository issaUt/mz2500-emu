#include "video/graphics_frame.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>

int main()
{
    GraphicsFrame frame;
    // Graphics palette 8Dh must not blank text colour 5. DAC changes still apply.
    {
        auto pal = std::make_unique<GraphicsFrame>();
        pal->write_expanded_palette(13u << 9, 0x3a);
        pal->write_expanded_palette((13u << 9) | 0x100, 7);
        for (unsigned entry : {0x0du, 0u, 0x1du}) {
            pal->set_palette(13, entry);
            if (pal->expanded_text_palette()[5] != TextRgb{48,112,160}) return 26;
        }
        pal->write_expanded_palette(13u << 9, 0x0f);
        if (pal->expanded_text_palette()[5] != TextRgb{0,112,240}) return 27;
    }
    const auto write_register = [&](unsigned reg, unsigned value) {
        frame.select(reg);
        frame.write_register(value);
    };
    write_register(14, 0x1d);
    write_register(10, 200);
    write_register(24, 255);
    write_register(18, 0x3f);
    write_register(19, 0x1f);
    write_register(22, 200);

    // Two adjacent pixels share the high nibble but use different low
    // plane bits. G16 should make them the same colour without moving them.
    frame.write(0x22, 0, 0x03); // High nibble: red on both pixels.
    frame.write(0x21, 0, 0x02); // Low nibble: blue on the second pixel.
    std::array<std::uint8_t, text_width * 3> before{}, after{}, restored{};
    if (!frame.render(before.data(), nullptr, false, 0, 1)) return 1;
    if (std::equal(before.begin(), before.begin() + 3, before.begin() + 6)) return 2;
    frame.set_g16(true);
    if (!frame.render(after.data(), nullptr, false, 0, 1)) return 3;
    const std::array<std::uint8_t, 3> red{127, 0, 0};
    if (!std::equal(red.begin(), red.end(), after.begin()) ||
        !std::equal(red.begin(), red.end(), after.begin() + 6)) return 4;
    frame.set_g16(false);
    if (!frame.render(restored.data(), nullptr, false, 0, 1) || restored != before) return 5;

    // 320x200, 16 colours, two pages. Row n of the memory has pixel n lit.
    GraphicsFrame rows;
    const auto set = [&](unsigned reg, unsigned value) { rows.select(reg); rows.write_register(value); };
    const auto address = [&](unsigned reg, unsigned value) { set(reg, value & 255); set(reg + 1, value >> 8); };
    set(14, 0x15);
    address(8, 0);
    address(10, 200);
    set(24, 255);
    address(18, 0x1f3f);
    address(16, 0);
    address(20, 0);
    address(22, 200);
    for (unsigned n = 0; n < 200; ++n) rows.write(0x20, n * 40 + n / 8, 1u << (n % 8));
    auto picture_storage = std::make_unique<std::array<std::uint8_t, text_width * text_height * 3>>();
    auto& picture = *picture_storage;
    const auto shown = [&](unsigned line) {
        rows.render(picture.data(), nullptr, false, line, line + 1);
        for (unsigned x = 0; x < 320; ++x) if (picture[(line * text_width + x * 2) * 3 + 2]) return x;
        return 999u;
    };
    for (unsigned y = 0; y < 200; ++y) {
        rows.begin_row(y);
        if (y == 50) address(16, 80 * 40); // SAD0 is loaded at the top only.
        // The mirror: each row from 100 on is announced one scan line early,
        // while the row before it is still displayed.
        const unsigned expected = y < 100 ? y : 199 - y;
        if (shown(y * 2) != expected) return 6;
        if (y >= 99 && y < 199) {
            address(22, 250);
            address(20, (199 - (y + 1)) * 40);
            address(22, y + 1);
        }
        if (shown(y * 2 + 1) != expected) return 7;
    }
    // Without a further match the counter runs on from the address in SAD2.
    address(16, 0);
    address(20, 10 * 40);
    address(22, 100);
    for (unsigned y = 0; y < 200; ++y) {
        rows.begin_row(y);
        if (shown(y * 2) != (y < 100 ? y : y - 90)) return 8;
    }

    {
    // Observe the displayed byte, rather than the private address cache.
    auto late_storage = std::make_unique<GraphicsFrame>();
    auto& late = *late_storage;
    const auto set = [&](unsigned reg, unsigned value) {
        late.select(reg); late.write_register(value);
    };
    const auto set_address = [&](unsigned reg, unsigned value) {
        set(reg, value & 255); set(reg + 1, value >> 8);
    };
    set(14, 0x14); set(10, 200); set(24, 15);
    set_address(18, 0x7fff); set_address(16, 0x100); set_address(22, 250);
    const auto displays = [&](unsigned row, unsigned source) {
        for (unsigned a = 0; a < 0x2000; ++a) late.write(0x20, a, 0);
        late.write(0x20, source, 1);
        late.render(picture.data(), nullptr, false, row * 2, row * 2 + 1);
        return picture[(row * 2 * text_width) * 3 + 2] != 0;
    };
    late.begin_row(0);
    set_address(20, 0x220); set_address(22, 0);
    if (!displays(0, 0x320)) return 9;
    set(20, 0x40);
    if (!displays(0, 0x340)) return 10; // Do not retain the previous low bit.
    set(21, 0);
    if (!displays(0, 0x140)) return 11; // Nor the previous high byte.
    set_address(22, 250); set_address(20, 0x20); set_address(22, 1);
    if (!displays(0, 0x140)) return 12; // Preparing a later row preserves this one.
    late.begin_row(1);
    if (!displays(1, 0x20)) return 13; // An early match clears the old counter.
    set(21, 2);
    if (!displays(1, 0x220)) return 14;
    set_address(22, 250); set_address(16, 0xf0); set_address(18, 0xff);
    late.begin_row(0); late.begin_row(1);
    if (!displays(1, 0x18)) return 15; // Wrap includes its last byte.
    set_address(20, 0x80); set_address(22, 1);
    if (!displays(1, 0x98)) return 16;
    }

    {
    // RFGATE hardware oracle: after the split, temporarily moving SLN1
    // to 250 does not re-enable Page0 dot scrolling. Page1 stays fixed.
    auto gate_storage = std::make_unique<GraphicsFrame>();
    auto& gate = *gate_storage;
    const auto set = [&](unsigned reg, unsigned value) {
        gate.select(reg); gate.write_register(value);
    };
    const auto addr = [&](unsigned reg, unsigned value) {
        set(reg, value & 255); set(reg + 1, value >> 8);
    };
    set(14, 0x14); addr(10, 200); set(24, 255);
    addr(18, 0x1fff); addr(16, 0); addr(20, 0); addr(22, 100);
    set(15, 7);
    for (unsigned a = 0; a < 0x2000; ++a) {
        if (a % 8 == 0) gate.write(0x20, a, 1);
        gate.write(0x25, a, 8);
    }
    const auto positions = [&](unsigned line, bool scrolling) {
        gate.render(picture.data(), nullptr, false, line, line + 1);
        const auto channel = [&](unsigned x, unsigned c) {
            return picture[(line * text_width + x) * 3 + c];
        };
        return channel(scrolling ? 142 : 128, 2) == 127 &&
            channel(scrolling ? 128 : 142, 2) == 0 && channel(102, 1) == 127;
    };
    for (unsigned y = 0; y < 200; ++y) {
        gate.begin_row(y);
        if (!positions(y * 2, y < 100)) return 17;
        if (y == 120) addr(22, 250);
        if (y == 140) addr(22, 100);
        if (!positions(y * 2 + 1, y < 100)) return 18;
    }
    gate.begin_row(0);
    if (!positions(0, true)) return 19; // The next picture starts afresh.
    }

    // The existing 24kHz path must retain all 400 independent rows, including
    // both halves of VRAM, when a SAD2 split and fine scroll are combined.
    for (unsigned mode : {3u, 0x93u}) for (unsigned fine : {0u, 3u}) {
        auto storage = std::make_unique<GraphicsFrame>();
        auto& full = *storage;
        const auto set = [&](unsigned reg,unsigned value){full.select(reg);full.write_register(value);};
        const auto addr = [&](unsigned reg,unsigned value){set(reg,value&255);set(reg+1,value>>8);};
        set(14,mode);set(24,15);addr(10,400);addr(18,0x7fff);
        addr(16,0);addr(20,10*80);addr(22,200);set(15,fine);
        for(unsigned y=0;y<400;++y){
            const unsigned a=y*80+y/8;
            full.write(0x20|((a&0x2000)?1:0)|((a&0x4000)?8:0),a&0x1fff,1u<<(y%8));
        }
        for(unsigned y=0;y<400;++y)full.begin_row(y);
        if(!full.render(picture.data()))return 20;
        const auto before=picture;
        if (mode == 0x93) {
            set(24,0);
            if (full.render(picture.data())) return 24;
            set(24,255);
            if (!full.render(picture.data()) || picture != before) return 25;
        }
        apply_crt_scanlines(picture.data(),false);
        if(picture!=before)return 21;
        for(unsigned y=0;y<400;++y){
            const unsigned source=y<200?y:y-190;
            const unsigned x=source+(y<200?fine:0);
            const auto at=(y*text_width+x)*3;
            if(picture[at] || picture[at+1] || picture[at+2]!=127)return 22;
            if(picture[at+3] || picture[at+4] || picture[at+5])return 23;
        }
    }
}
