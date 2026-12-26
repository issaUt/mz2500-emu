#include "video/graphics_frame.h"

#include <algorithm>
#include <array>
#include <cstdint>

int main()
{
    GraphicsFrame frame;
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
    std::array<std::uint8_t, text_width * text_height * 3> picture{};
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
}
