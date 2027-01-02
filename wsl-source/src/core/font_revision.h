#pragma once
#include "core/rom_sha256.h"
#include <array>
#include <string>
#include <string_view>
struct FontRomVersion { const char* version; std::size_t size; const char* sha256; };
inline constexpr FontRomVersion font_rom_versions[]{
#include "core/font_rom_versions.inc"
};
inline std::string font_revision(const std::uint8_t* data, std::size_t size) {
    if (!data) return {};
    const bool registered_size = std::any_of(std::begin(font_rom_versions), std::end(font_rom_versions),
        [size](const auto& entry) { return size == entry.size; });
    if (!registered_size) return {};
    const auto digest = rom_identity::sha256(data, size);
    for (const auto& entry : font_rom_versions)
        if (size == entry.size && digest == entry.sha256) return entry.version;
    return {}; // Identification never controls ROM loading or changes the selected ROM.
}
