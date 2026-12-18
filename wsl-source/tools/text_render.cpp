#include "video/text_frame.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

static std::vector<std::uint8_t> load(const char* path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

int main(int argc, char** argv)
{
    if (argc != 4) {
        std::fputs("usage: text_render TVRAM.bin KANJI.ROM screen.ppm\n", stderr);
        return 2;
    }
    const auto text = load(argv[1]);
    const auto font = load(argv[2]);
    if (text.size() != 0x1800 || font.size() < text_font_size) {
        std::fputs("expected a 6 KiB TVRAM dump and a KANJI ROM\n", stderr);
        return 2;
    }
    std::ofstream output(argv[3], std::ios::binary);
    output << "P6\n640 400\n255\n";
    std::vector<std::uint8_t> rgb(text_width * text_height * 3);
    render_text(text.data(), font.data(), rgb.data());
    output.write(reinterpret_cast<const char*>(rgb.data()), rgb.size());
    if (!output) {
        std::fputs("failed to write screen image\n", stderr);
        return 1;
    }
    return 0;
}
