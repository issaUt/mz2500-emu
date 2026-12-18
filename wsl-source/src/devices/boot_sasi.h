#pragma once

#include <array>
#include <cstdint>
#include <fstream>
#include <functional>
#include <filesystem>
#include <vector>

class BootSasi {
public:
    unsigned take_activity()
    {
        const auto activity = active_units;
        active_units = 0;
        return activity;
    }

    bool open(const std::filesystem::path& path, bool allow_write = false, unsigned unit = 0)
    {
        if (unit >= drives.size() || phase != idle) return false;
        // Prepare a separate stream: a failed reopen must preserve the live drive.
        auto mode = std::ios::in | std::ios::binary | std::ios::ate;
        if (allow_write) mode |= std::ios::out;
        std::fstream candidate(path, mode);
        const auto size = candidate.tellg();
        if (size <= 0 || size % sector_size != 0) return false;
        auto& drive = drives[unit];
        drive.image = std::move(candidate);
        drive.sectors = static_cast<std::uint64_t>(size) / sector_size;
        drive.writable = allow_write;
        drive.sense = 0;
        return true;
    }

    using WriteThrough = std::function<bool(unsigned, std::uint64_t, const std::vector<std::uint8_t>&)>;
    void set_write_through(WriteThrough callback) { write_through = std::move(callback); }

    bool busy() const { return phase != idle; }

    enum class UnmountResult { ok, busy, io_error, close_error };

    UnmountResult unmount(unsigned unit)
    {
        if (unit >= drives.size() || busy()) return UnmountResult::busy;
        auto& drive = drives[unit];
        auto& file = drive.image;
        if (file.is_open()) {
            if (drive.writable) {
                file.flush();
                if (!file) return UnmountResult::io_error;
            } else {
                // A previous read error is not a close failure.
                file.clear();
            }
            file.close();
            if (file.fail()) {
                // close can report failure even after releasing the handle.
                if (!file.is_open()) drive = Drive{};
                return UnmountResult::close_error;
            }
        }
        drive = Drive{};
        active_units &= ~(1u << unit);
        return UnmountResult::ok;
    }

    unsigned read(unsigned port)
    {
        if (port == 0xa5) return phase;
        switch (phase) {
        case data_in: {
            if (cdb[0] == 0x08) active_units |= 1u << (cdb[1] >> 5);
            const auto value = data[cursor++];
            if (cursor == data.size()) phase = status;
            return value;
        }
        case status:
            phase = message;
            return result;
        case message:
            phase = idle;
            return 0;
        default:
            return 0xff;
        }
    }

    void write(unsigned port, unsigned value)
    {
        if (port == 0xa5) {
            if (value & 0x40) {
                phase = idle;
                command_bytes = 0;
            } else if ((value & 0x20) && phase == idle && selected == 1 && (drives[0].sectors || drives[1].sectors)) {
                phase = selecting;
            } else if (value == 0 && phase == selecting) {
                phase = command;
                command_bytes = 0;
            }
        } else if (phase == command) {
            cdb[command_bytes++] = value;
            if (command_bytes == cdb.size()) execute();
        } else if (phase == data_out) {
            active_units |= 1u << (cdb[1] >> 5);
            data[cursor++] = value;
            if (cursor == data.size()) commit_write();
        } else if (phase == idle) {
            selected = value;
        }
    }

    bool transfer_active() const { return phase == data_in || phase == data_out; }

    template<class Archive> void snapshot(Archive& a)
    {
        auto state = static_cast<unsigned>(phase);
        a(write_offset, cursor, state, selected, command_bytes, result, cdb, active_units);
        a.buffer(data, 256 * sector_size);
        for (auto& drive : drives) a(drive.sense);
        a.require(state == idle || state == selecting || state == command || state == data_out ||
            state == data_in || state == status || state == message);
        a.require(state != command || command_bytes < cdb.size());
        a.require((state != data_in && state != data_out) || cursor < data.size());
        a.require(state != data_out || (cdb[1] >> 5) < drives.size());
        if (a.reading()) phase = static_cast<Phase>(state);
    }

private:
    enum Phase : unsigned {
        idle = 0x00, selecting = 0x20, command = 0xa8,
        data_out = 0xa0, data_in = 0xa4, status = 0xac, message = 0xbc,
    };
    static constexpr unsigned sector_size = 256;

    void execute()
    {
        const auto lba = ((cdb[1] & 31u) << 16) | (cdb[2] << 8) | cdb[3];
        const auto count = cdb[4] == 0 ? 256u : unsigned(cdb[4]);
        result = 0;
        phase = status;
        cursor = 0;
        const auto unit = cdb[1] >> 5;
        if (unit >= drives.size()) { result = 2; return; }
        auto& [image, sectors, writable, sense] = drives[unit];
        if (!sectors && cdb[0] != 0x03) {
            result = 2;
        } else if (cdb[0] == 0x08 && lba < sectors && count <= sectors - lba) {
            active_units |= 1u << unit;
            data.resize(count * sector_size);
            image.clear();
            image.seekg(std::uint64_t(lba) * sector_size);
            if (image.read(reinterpret_cast<char*>(data.data()), data.size())) phase = data_in;
            else result = 2;
        } else if (cdb[0] == 0x0a) {
            if (!writable || lba >= sectors || count > sectors - lba) {
                result = 2;
            } else {
                data.resize(count * sector_size);
                write_offset = std::uint64_t(lba) * sector_size;
                phase = data_out;
            }
        } else if (cdb[0] == 0x03) {
            data = {sense, 0, 0, 0};
            phase = data_in;
        } else if (cdb[0] != 0x00 && cdb[0] != 0x01 && !(cdb[0] == 0x0b && lba < sectors)) {
            result = 2;
        }
        sense = result ? (cdb[0] == 0x0a && !writable ? 0x27 : 0x20) : 0;
    }

    void commit_write()
    {
        const unsigned unit = cdb[1] >> 5;
        auto& [image, sectors, writable, sense] = drives[unit];
        if (write_through && !write_through(unit, write_offset, data)) {
            result = 2;
            sense = 0x0c;
            phase = status;
            return;
        }
        image.clear();
        image.seekp(write_offset);
        image.write(reinterpret_cast<const char*>(data.data()), data.size());
        image.flush();
        if (!image) {
            result = 2;
            sense = 0x0c;
        }
        phase = status;
    }

    struct Drive {
        std::fstream image;
        std::uint64_t sectors = 0;
        bool writable = false;
        std::uint8_t sense = 0;
    };
    std::array<Drive, 2> drives;
    WriteThrough write_through;
    std::uint64_t write_offset = 0;
    std::vector<std::uint8_t> data;
    std::size_t cursor = 0;
    Phase phase = idle;
    unsigned selected = 0, command_bytes = 0, result = 0;
    std::array<std::uint8_t, 6> cdb{};
    unsigned active_units = 0;
};
