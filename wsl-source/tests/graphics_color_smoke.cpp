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
}
