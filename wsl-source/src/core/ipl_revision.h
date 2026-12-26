#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

// Build label only: this is not an authenticity or ROM compatibility check.
inline std::string ipl_revision(const std::uint8_t* data, std::size_t size)
{
    if (!data || size != 0x8000) return {};
    constexpr std::string_view magic = "IPL_COMPAT";
    const auto* field = data + 0x7fe0;
    for (std::size_t i = 0; i < magic.size(); ++i)
        if (field[i] != magic[i]) return {};
    // Legacy ASCII must be checked before the binary reserved area: its
    // decimal revision can occupy bytes 14 and later. Malformed legacy
    // labels must not silently become a binary 32.114.x version.
    if (field[10] == ' ' && field[11] == 'r') {
        std::size_t end = 12;
        if (field[end] < '1' || field[end] > '9') return {};
        while (end < 32 && field[end] >= '0' && field[end] <= '9') ++end;
        if (end - 12 > 9) return {};
        for (auto i = end; i < 32; ++i) if (field[i] != 0) return {};
        return std::string(reinterpret_cast<const char*>(field), end);
    }
    for (std::size_t i = 14; i < 32; ++i) if (field[i] != 0) return {};
    const unsigned revision = unsigned(field[12]) | (unsigned(field[13]) << 8);
    return "IPL_COMPAT " + std::to_string(field[10]) + "." +
        std::to_string(field[11]) + "." + std::to_string(revision);
}
