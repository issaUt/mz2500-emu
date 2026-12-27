#pragma once

#include <array>
#include <cstdint>
#include <fstream>
#include <filesystem>
#include <vector>

namespace mzt_tape {

inline constexpr unsigned sample_rate = 48000;

// MZ-80B/2000 tape encoding. Each byte starts with a long pulse and
// sends its eight bits MSB first. The checksum counts set data bits.
struct BootRecord {
    std::array<std::uint8_t,128> header{};
    std::vector<std::uint8_t> body;
    std::size_t end_sample = 0;
};

inline bool read(const char* filename, std::vector<std::int16_t>& samples, BootRecord* first = nullptr)
{
    std::ifstream input(std::filesystem::u8path(filename), std::ios::binary);
    if (!input) return false;

    constexpr std::size_t max_samples = 32 * 1024 * 1024;
    if (input.seekg(0, std::ios::end).tellg() > 256 * 1024) return false;
    input.seekg(0);
    const auto pulse = [&](bool long_pulse, unsigned count = 1) {
        const unsigned half_width = long_pulse ? 16 : 8;
        for (unsigned i = 0; i < count; ++i) {
            samples.insert(samples.end(), half_width, 12000);
            samples.insert(samples.end(), half_width, -12000);
        }
    };
    const auto byte = [&](unsigned value) {
        pulse(true);
        unsigned ones = 0;
        for (unsigned bit = 0x80; bit; bit >>= 1) {
            const bool set = (value & bit) != 0;
            pulse(set);
            ones += set;
        }
        return ones;
    };
    const auto block = [&](const auto& bytes, unsigned leader, unsigned mark) {
        samples.insert(samples.end(), sample_rate, -12000);
        pulse(false, leader);
        pulse(true, mark);
        pulse(false, mark + 1);
        unsigned checksum = 0;
        for (const auto value : bytes) checksum += byte(value);
        byte((checksum >> 8) & 0xff);
        byte(checksum & 0xff);
        pulse(true);
    };

    std::array<std::uint8_t, 128> header{};
    while (input.peek() != std::char_traits<char>::eof()) {
        if (!input.read(reinterpret_cast<char*>(header.data()), header.size())) return false;
        const unsigned size = header[0x12] | (unsigned(header[0x13]) << 8);
        if (!size) return false;
        std::vector<std::uint8_t> body(size);
        if (!input.read(reinterpret_cast<char*>(body.data()), body.size())) return false;

        // Bound the expanded audio buffer before emitting the next record.
        constexpr std::size_t framing = 2 * sample_rate + 33000 * 16 + 4096;
        if (samples.size() + framing + (header.size() + body.size() + 4) * 9 * 32 > max_samples)
            return false;
        block(header, 22000, 40);
        pulse(true, 3);
        block(body, 11000, 20);
        if (first && !first->end_sample) {
            first->header = header;
            first->body.swap(body);
            first->end_sample = samples.size();
        }
    }
    if (input.bad() || samples.empty()) return false;
    samples.insert(samples.end(), sample_rate / 10, -12000);
    return true;
}

} // namespace mzt_tape
