#pragma once

#include <chrono>
#include <ctime>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <system_error>

class StateSlots {
public:
    static constexpr unsigned count = 10;

    explicit StateSlots(const std::filesystem::path& executable_directory)
        : directory(executable_directory / "states") {}

    std::filesystem::path path(unsigned slot) const
    {
        if (slot >= count) return {};
        return directory / ("slot-" + std::to_string(slot) + ".mzstate");
    }

    template<class WriteState>
    bool save(unsigned slot, WriteState write_state) const
    {
        const auto target = path(slot);
        if (target.empty()) return false;
        std::error_code error;
        std::filesystem::create_directories(directory, error);
        if (error) return false;
        auto staging = target;
        staging += ".tmp-" + std::to_string(std::random_device{}());
        if (!std::filesystem::create_directory(staging, error)) return false;
        const auto temporary = staging / target.filename();
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        const bool written = out && write_state(out);
        out.close();
        if (written && out) {
            std::filesystem::rename(temporary, target, error);
            if (!error) {
                std::filesystem::remove(staging, error);
                return true;
            }
        }
        std::filesystem::remove(temporary, error);
        std::filesystem::remove(staging, error);
        return false;
    }

    std::string label(unsigned slot) const
    {
        const auto prefix = "#" + std::to_string(slot) + "  ";
        std::error_code error;
        const auto modified = std::filesystem::last_write_time(path(slot), error);
        if (error) return prefix + "Empty";
        const auto wall = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
            modified - decltype(modified)::clock::now() + std::chrono::system_clock::now());
        const auto time = std::chrono::system_clock::to_time_t(wall);
        const auto* local = std::localtime(&time);
        char date[32]{};
        if (local && std::strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", local)) return prefix + date;
        return prefix + "Saved";
    }

    std::ifstream open(unsigned slot) const
    {
        return std::ifstream(path(slot), std::ios::binary);
    }

private:
    std::filesystem::path directory;
};
