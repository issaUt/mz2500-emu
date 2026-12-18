#pragma once
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <vector>
#include <cstdint>
#include <iterator>
#include <chrono>
#include <atomic>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
inline bool floppy_writable(const std::filesystem::path& path,const std::vector<std::uint8_t>& image) {
 if(path.empty() || image.size()<0x2b0 || image[0x1a]!=0) return false;
 std::fstream probe(path,std::ios::in|std::ios::out|std::ios::binary);
 return bool(probe);
}
// Forced media protection is effective for this insertion only, not a saved drive preference.
inline bool floppy_mount_readonly(const std::filesystem::path& path,const std::vector<std::uint8_t>& image,bool requested,bool host_writable=true) {
 return requested || !host_writable || !floppy_writable(path,image);
}
inline bool save_floppy_image(const std::filesystem::path& path,const std::vector<std::uint8_t>& previous,const std::vector<std::uint8_t>& next) {
 if(next.size()<0x2b0 || !floppy_writable(path,previous)) return false;
 const auto unchanged=[&](){std::ifstream in(path,std::ios::binary);std::vector<std::uint8_t> actual{std::istreambuf_iterator<char>(in),{}};return !in.bad() && actual==previous;};
 if(!unchanged()) return false;
 // Stage on the destination filesystem; publish a complete image or leave it untouched.
 static std::atomic<unsigned> serial{0};std::error_code ec;
 auto stage=path.parent_path()/(".mz2500-fd-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+"-"+std::to_string(serial++));
 if(!std::filesystem::create_directory(stage,ec)) return false;
 auto temp=stage/"image.d88";
 std::ofstream out(temp,std::ios::binary|std::ios::trunc);out.write(reinterpret_cast<const char*>(next.data()),next.size());out.close();
 bool ok=bool(out) && unchanged();
 if(ok) {
#ifdef _WIN32
  ok=MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
#else
  std::filesystem::rename(temp,path,ec);ok=!ec;
#endif
 }
 std::filesystem::remove(temp,ec);std::filesystem::remove(stage,ec);
 return ok;
}

// Empty MZ data disk with a root directory and allocation bitmap.
inline std::vector<std::uint8_t> blank_floppy_image(bool double_density)
{
    constexpr unsigned header_size = 0x2b0, sector_size = 256, sector_count = 16;
    constexpr unsigned record_size = 16 + sector_size, track_size = sector_count * record_size;
    const unsigned tracks = double_density ? 160 : 80;
    const unsigned blocks = tracks * sector_count / 2;
    std::vector<std::uint8_t> image(header_size + tracks * track_size);
    std::copy_n("BLANK", 5, image.begin());
    image[0x1b] = double_density ? 0x10 : 0;
    const auto put_le32 = [&](unsigned offset, unsigned value) {
        for (unsigned i = 0; i < 4; ++i) image[offset + i] = std::uint8_t(value >> (8 * i));
    };
    put_le32(0x1c, unsigned(image.size()));
    for (unsigned track = 0; track < tracks; ++track) {
        const auto offset = header_size + track * track_size;
        put_le32(0x20 + track * 4, offset);
        for (unsigned sector = 0; sector < sector_count; ++sector) {
            auto record = image.begin() + offset + sector * record_size;
            record[0] = std::uint8_t(track / 2);
            record[1] = std::uint8_t(track % 2);
            record[2] = std::uint8_t(sector + 1);
            record[3] = 1;
            record[4] = sector_count;
            record[15] = 1;
            std::fill_n(record + 16, sector_size, 0xbf);
        }
    }
    // Logical record zero starts on side 1. The root directory is on side 0.
    const auto boot = image.begin() + header_size + track_size + 16;
    for (unsigned sector = 0; sector < sector_count; ++sector)
        std::fill_n(boot + sector * record_size, sector_size, 0);
    boot[0] = 4;
    const auto bitmap = boot + (sector_count - 1) * record_size;
    bitmap[0] = 1;
    bitmap[1] = bitmap[2] = 0x18;
    bitmap[4] = std::uint8_t(blocks);
    bitmap[5] = std::uint8_t(blocks >> 8);
    bitmap[255] = 1;
    for (unsigned sector = 0; sector < 8; ++sector) {
        const auto directory = image.begin() + header_size + sector * record_size + 16;
        std::fill_n(directory, sector_size, 0);
        for (unsigned entry = 0; entry < 8; ++entry)
            std::fill_n(directory + entry * 32 + 1, 17, 0x0d);
    }
    image[header_size + 16] = 0x80;
    // The MZ floppy interface presents the complement of bytes stored on disk.
    for (unsigned offset = header_size; offset < image.size(); offset += record_size)
        for (unsigned i = 16; i < record_size; ++i) image[offset + i] ^= 0xff;
    return image;
}

inline bool create_floppy_image(const std::filesystem::path& path, const std::vector<std::uint8_t>& image)
{
    // Publish the complete file without replacing a destination, including one created concurrently.
    static std::atomic<unsigned> serial{0};
    std::error_code error;
    const auto stage = path.parent_path() / (".mz2500-new-fd-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" +
        std::to_string(serial++));
    if (!std::filesystem::create_directory(stage, error)) return false;
    const auto temporary = stage / "image.d88";
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char*>(image.data()), image.size());
    output.close();
    bool created = bool(output);
    if (created) {
#ifdef _WIN32
        created = MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH) != 0;
#else
        std::filesystem::create_hard_link(temporary, path, error);
        created = !error;
#endif
    }
    std::filesystem::remove(temporary, error);
    std::filesystem::remove(stage, error);
    return created;
}
