#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <vector>
#include <functional>
#include "devices/boot_audio.h"
// FDC I/O for D88 images. D88 stores uninverted media bytes.
class BootFloppy {
public:
    explicit BootFloppy(const std::vector<std::uint8_t>& image, bool idle_force_type1 = true)
        : image(image), idle_force_type1(idle_force_type1) {}

    bool reading_sector() const { return remaining != 0; }
    bool writing_sector() const { return remaining != 0 && writing(); }

    void reset_disk_state()
    {
        media_changed();
        track = cylinder = head = command = id_index = data_register = 0;
        sector = 1;
        mfm = step_in = true;
        address_bytes = {};
        data_ready_tick = position = sector_start = 0;
    }

    template<class Archive> void snapshot(Archive& a, bool discard = false)
    {
        a(bytes_read, sector_size, track, cylinder, head, sector, command, id_index,
            data_register, remaining, status, multi_read, read_id, mfm, step_in, address_bytes,
            data_ready_tick, seek_ready_tick, activity_until, position, sector_start);
        if (a.reading() && discard) {
            a.require(!reading_sector());
            reset_disk_state();
            return;
        }
        const auto size = read_id ? address_bytes.size() : image.size();
        a.require(head <= 1 && track <= 255 && cylinder <= 83 && sector <= 255);
        a.require(!remaining || (position < size && remaining <= size - position));
        a.require(!sector_size || (sector_start < image.size() && sector_size <= image.size() - sector_start));
    }

    using Writer = std::function<bool(const std::vector<std::uint8_t>&)>;
    void set_writer(Writer value) { writer=std::move(value); }
    bool protected_disk() const { return write_protected || image.size()<0x2b0 || image[0x1a]!=0 || !writer; }
    bool set_write_protected(bool value) {
        if (remaining || (!value && (image.size()<0x2b0 || image[0x1a]!=0 || !writer))) return false;
        write_protected=value;return true;
    }

    void media_changed()
    {
        seek_ready_tick = remaining = bytes_read = sector_size = activity_until = 0;
        write_buffer.clear();
        multi_read = read_id = false;
        status = image.empty() ? 0x7f : 0xdb;
    }

    bool active(std::uint64_t tick) const
    {
        return !image.empty() && (tick < activity_until || tick < seek_ready_tick);
    }

    void write(unsigned port, unsigned value, std::uint64_t tick)
    {
        finish_format_at_index(tick);
        switch (port) {
        case 0xd9: track = value ^ 0xff; break;
        case 0xda: sector = value ^ 0xff; break;
        case 0xdb:
            data_register = value ^ 0xff;
            if (writing() && remaining && tick>=data_ready_tick) {
                write_buffer.push_back(static_cast<std::uint8_t>(data_register));
                const bool crc_token = formatting() && data_register == 0xf7;
                remaining -= std::min(remaining, crc_token ? 2u : 1u);
                const auto byte_ticks=(high_density()?16:mfm?32:64)*clocks_per_us;
                data_ready_tick=std::max(tick+4*clocks_per_us,data_ready_tick+byte_ticks * (crc_token ? 2 : 1));mark_activity(tick);
                if (!remaining && !formatting()) finish_write();
                if (!remaining && formatting()) finish_format();
            }
            break;
        case 0xdd: head = value & 1; break;
        case 0xde: mfm = !(value & 1); break;
        case 0xd8: {
            const bool searching_next = multi_read && !remaining && tick < seek_ready_tick;
            const bool busy = remaining || tick < seek_ready_tick;
            // The compatibility IPL uses a neutral abort status after a failed
            // multi-sector search. A completed read still exposes Type I status.
            const bool ended_multi_read = multi_read && !image.empty() && (status & 0x10);
            const bool data_crc_error = ((command >> 4) == 8 || (command >> 4) == 9) &&
                (status & 0x18) == 0x10;
            command = value ^ 0xff;
            multi_read = read_id = false;
            write_buffer.clear();
            const auto type = command >> 4;
            if (type < 8) {
                const auto previous_cylinder = cylinder;
                if (type == 0) cylinder = track = 0;
                else if (type == 1) {
                    cylinder = std::min(data_register, max_cylinder());
                    step_in = cylinder > previous_cylinder;
                    track = cylinder;
                } else {
                    if (type >= 4) step_in = type < 6;
                    cylinder = unsigned(std::clamp(int(cylinder) + (step_in ? 1 : -1), 0, int(max_cylinder())));
                    if (command & 0x10) track = (track + (step_in ? 1u : 255u)) & 0xff;
                }
                id_index = 0;
                remaining = 0;
                status = cylinder == 0 ? 0xdb : 0xdf;
                const auto steps = previous_cylinder > cylinder ? previous_cylinder - cylinder : cylinder - previous_cylinder;
                constexpr std::array normal_rates{6000u, 12000u, 20000u, 30000u};
                constexpr std::array high_rates{3000u, 6000u, 10000u, 16000u};
                const auto step_us = (high_density() ? high_rates : normal_rates)[command & 3];
                seek_ready_tick = tick + (300 + steps * step_us) * clocks_per_us;
                mark_activity(seek_ready_tick);
            } else if (type == 8 || type == 9 || type == 0x0c) {
                multi_read = type == 9;
                read_id = type == 0x0c;
                seek_ready_tick = 0;
                start_read();
                // A new read command takes time to reach the first data field.
                // Reads of the data register before DRQ must leave the transfer intact.
                // Allow the first ID search and data gap before Read Multiple starts.
                const unsigned first_data_delay_us = multi_read ? 6400 : 200;
                data_ready_tick = tick + first_data_delay_us * clocks_per_us;
                mark_activity(tick);
            } else if (type==0x0a || type==0x0b) {
                multi_read=type==0x0b;read_id=false;seek_ready_tick=0;
                if (protected_disk()) { remaining=0;status=0xbf; }
                else { start_read();if(remaining) status=0xff;data_ready_tick=tick+BootAudio::cpu_hz/5000; }
                mark_activity(tick);
            } else if (type == 0x0f) {
                remaining = sector_size = 0;
                seek_ready_tick = 0;
                status = protected_disk() ? 0xbf : 0xff;
                if (!protected_disk()) {
                    const auto revolution = BootAudio::cpu_hz / (high_density() ? 6u : 5u);
                    const auto byte_ticks = (high_density() ? 16 : mfm ? 32 : 64) * clocks_per_us;
                    data_ready_tick = tick + BootAudio::cpu_hz / 5000;
                    format_end_tick = data_ready_tick + revolution;
                    remaining = revolution / byte_ticks;
                    mark_activity(tick);
                }
            } else if (type == 0x0e) {
                remaining = 0;
                status = 0xef;
            } else if (type == 0x0d) {
                if (searching_next) {
                    status = 0xff;
                } else if (busy || data_crc_error) {
                    // An interrupted transfer or a completed data CRC error
                    // still reports the Type II result, with BUSY and DRQ clear.
                    status |= 0x03;
                } else if (idle_force_type1 || ended_multi_read) {
                    command = 0; // An idle Force Interrupt selects Type I status.
                    status = cylinder == 0 ? 0xdb : 0xdf;
                } else {
                    status = image.empty() ? 0x7f : 0xff;
                }
                seek_ready_tick = remaining = 0;
            }
            break;
        }
        }
    }

    unsigned read(unsigned port, std::uint64_t tick)
    {
        finish_format_at_index(tick);
        advance_unread(tick);
        switch (port) {
        case 0xd8: {
            auto report = tick < seek_ready_tick ? (multi_read ? 0xfe : 0xda) :
                remaining != 0 ? (tick < data_ready_tick ? 0xfe : 0xfc) : status;
            if ((command >> 4) < 8 && !image.empty()) {
                const auto revolution = BootAudio::cpu_hz / (high_density() ? 6u : 5u);
                if (tick % revolution < 5000 * clocks_per_us) report &= ~0x02;
            }
            if(!(status&4)) report &= ~4u;
            if(protected_disk() && ((command>>4)<8 || writing() || (command>>4)==0x0f)) report &= ~0x40;
            return image.empty() ? report & 0x7f : report;
        }
        case 0xd9: return track ^ 0xff;
        case 0xda: return sector ^ 0xff;
        case 0xdb:
            if (!writing() && remaining != 0 && tick >= data_ready_tick) {
                --remaining;
                ++bytes_read;
                data_register = read_id ? address_bytes[position++] : image[position++];
                const auto byte_ticks = (high_density() ? 16 : mfm ? 32 : 64) * clocks_per_us;
                data_ready_tick = std::max(tick + 4 * clocks_per_us, data_ready_tick + byte_ticks);
                mark_activity(tick);
                if (remaining == 0 && multi_read && status == 0xff) {
                    sector = (sector + 1) & 0xff;
                    start_read();
                    if (remaining) data_ready_tick += (sector_size == 256 ? 112 : 176) * byte_ticks;
                    if (status == 0xef) {
                        // A missing next sector remains BUSY during the ID search.
                        seek_ready_tick = tick + BootAudio::cpu_hz * 5 / (high_density() ? 6 : 5);
                    }
                }
            }
            return data_register ^ 0xff;
        }
        return 0xff;
    }

    unsigned bytes_read = 0;
    unsigned sector_size = 0;

    bool matches_ram(const std::vector<std::uint8_t>& ram, std::size_t end) const
    {
        if (end >= ram.size() || end + 1 < sector_size) return false;
        const auto first = ram.begin() + end + 1 - sector_size;
        return std::equal(first, first + sector_size, image.begin() + sector_start,
            [](auto memory_byte, auto disk_byte) { return memory_byte == (disk_byte ^ 0xff); });
    }

private:
    static constexpr unsigned clocks_per_us = BootAudio::cpu_hz / 1000000;
    unsigned max_cylinder() const { return image.size() >= 0x2b0 && image[0x1b] == 0 ? 41 : 83; }
    bool high_density() const { return image.size() >= 0x2b0 && image[0x1b] == 0x20; }
    void mark_activity(std::uint64_t tick) { activity_until = tick + 100000 * clocks_per_us; }

    std::size_t le32(std::size_t offset) const
    {
        std::size_t result = 0;
        for (unsigned i = 0; i < 4; ++i) {
            result |= std::size_t(image[offset + i]) << (8 * i);
        }
        return result;
    }

    void advance_unread(std::uint64_t tick) {
        if (!multi_read || writing() || !remaining) return;
        const auto period=(high_density()?16:mfm?32:64)*clocks_per_us;
        // Read Multiple advances even without data-register reads; this
        // allows IOCS write verification to reach the next sector. Single reads
        // retain their first byte until the guest starts the transfer.
        while(remaining && tick>=data_ready_tick && tick-data_ready_tick>=period) {
            const auto count=std::min<std::uint64_t>(remaining,(tick-data_ready_tick)/period);
            if(!count) break;
            position+=count;remaining-=count;bytes_read+=count;
            data_register=read_id?address_bytes[position-1]:image[position-1];
            data_ready_tick+=count*period;status&=~4u;
            if(!remaining && multi_read) {
                sector=(sector+1)&255;
                start_read();status&=~4u;
                if ((status | 4u) == 0xef)
                    seek_ready_tick = tick + BootAudio::cpu_hz * 5 / (high_density() ? 6 : 5);
            }
        }
    }
    bool formatting() const { return (command >> 4) == 0x0f; }
    bool writing() const { return (command>>4)==0x0a || (command>>4)==0x0b || formatting(); }

    void finish_format_at_index(std::uint64_t tick)
    {
        if (formatting() && remaining && tick >= format_end_tick) finish_format();
    }

    void finish_format()
    {
        remaining = 0;
        status = 0xdf;
        if (protected_disk()) return;
        std::vector<std::uint8_t> records;
        std::vector<std::size_t> headers;
        std::array<std::uint8_t, 4> id{};
        bool pending_id = false;
        for (std::size_t i = 0; i < write_buffer.size(); ++i) {
            const auto mark = write_buffer[i];
            if (mark != 0xfe && mark != 0xfb && mark != 0xf8) continue;
            if (mfm && (i < 3 || write_buffer[i - 3] != 0xf5 ||
                write_buffer[i - 2] != 0xf5 || write_buffer[i - 1] != 0xf5)) continue;
            if (mark == 0xfe) {
                if (pending_id || write_buffer.size() - i < 6 || write_buffer[i + 5] != 0xf7) return;
                std::copy_n(write_buffer.begin() + i + 1, id.size(), id.begin());
                if (id[3] > 3) return;
                pending_id = true;
                i += 5;
            } else if (pending_id) {
                const unsigned length = 128u << id[3];
                if (write_buffer.size() - i < length + 2 || write_buffer[i + length + 1] != 0xf7) return;
                const auto header = records.size();
                headers.push_back(header);
                records.resize(header + 16);
                std::copy(id.begin(), id.end(), records.begin() + header);
                records[header + 6] = mfm ? 0 : 0x40;
                records[header + 7] = mark == 0xf8 ? 0x10 : 0;
                records[header + 14] = length & 0xff;
                records[header + 15] = length >> 8;
                for (unsigned j = 1; j <= length; ++j) {
                    const auto byte = write_buffer[i + j];
                    if (byte == 0xf7) return;
                    records.push_back(mfm && byte == 0xf5 ? 0xa1 : mfm && byte == 0xf6 ? 0xc2 : byte);
                }
                pending_id = false;
                i += length + 1;
            }
        }
        if (pending_id || headers.empty()) return;
        for (const auto header : headers) {
            records[header + 4] = headers.size() & 0xff;
            records[header + 5] = headers.size() >> 8;
        }
        if (replace_track(records)) {
            status = 0xff;
            id_index = 0;
        }
        write_buffer.clear();
    }

    bool replace_track(const std::vector<std::uint8_t>& records)
    {
        constexpr unsigned header_size = 0x2b0;
        const unsigned slot = 0x20 + 4 * (2 * cylinder + head);
        const auto disk_size = le32(0x1c);
        if (slot >= header_size || disk_size < header_size || disk_size > image.size()) return false;
        const auto offset = le32(slot);
        if (offset && (offset < header_size || offset >= disk_size)) return false;
        const auto start = offset ? offset : disk_size;
        auto end = disk_size;
        for (unsigned i = 0x20; i < header_size; i += 4) {
            const auto other = le32(i);
            if (other && (other < header_size || other >= disk_size || (i != slot && other == start)))
                return false;
            if (other > start) end = std::min(end, other);
        }
        auto replacement = image;
        replacement.erase(replacement.begin() + start, replacement.begin() + end);
        replacement.insert(replacement.begin() + start, records.begin(), records.end());
        const auto put_offset = [&](unsigned field, std::size_t value) {
            for (unsigned i = 0; i < 4; ++i) replacement[field + i] = std::uint8_t(value >> (8 * i));
        };
        put_offset(0x1c, disk_size - (end - start) + records.size());
        put_offset(slot, start);
        for (unsigned i = 0x20; i < header_size; i += 4) {
            const auto other = le32(i);
            if (i != slot && other > start) put_offset(i, other - (end - start) + records.size());
        }
        return writer(replacement);
    }
    void finish_write() {
        if (protected_disk() || write_buffer.size()!=sector_size || sector_start<16 || sector_start+sector_size>image.size()) {status=0xdf;return;}
        auto replacement=image;
        std::copy(write_buffer.begin(),write_buffer.end(),replacement.begin()+sector_start);
        replacement[sector_start-16+7]=(command&1)?0x10:0;
        replacement[sector_start-16+8]=0;
        if(!writer(replacement)) {status=0xdf;return;}
        status=0xff;write_buffer.clear();
        if(multi_read) {sector=(sector+1)&255;start_read();if(remaining) status=0xff;}
    }

    void start_read()
    {
        status = 0xef;
        remaining = 0;
        const auto slot = 0x20u + 4 * (2 * cylinder + head);
        if (slot + 4 > 0x2b0 || image.size() < 0x2b0) return;
        auto limit = le32(0x1c);
        auto cursor = le32(slot);
        if (limit > image.size() || cursor < 0x2b0 || cursor >= limit) return;
        for (auto next = 0x20u; next < 0x2b0; next += 4) {
            const auto offset = le32(next);
            if (offset > cursor && offset < limit) limit = offset;
        }
        if (limit - cursor < 16) return;
        const unsigned count = image[cursor + 4] | (image[cursor + 5] << 8);
        const auto initial = cursor;
        for (unsigned i = 0; i < count && limit - cursor >= 16; ++i) {
            const unsigned size = image[cursor + 14] | (image[cursor + 15] << 8);
            if (size > limit - cursor - 16) return;
            const auto error = image[cursor + 8] & 0xf0;
            const bool address_present = error != 0xe0 && (mfm == (image[cursor + 6] == 0));
            if (read_id && address_present && i >= id_index) {
                std::copy_n(image.begin() + cursor, 4, address_bytes.begin());
                // D88 extension: FX, then the two on-disk ID CRC bytes in wire order.
                if (image[cursor + 9] == 'F' && image[cursor + 10] == 'X' &&
                    image[cursor + 13] == 0) {
                    address_bytes[4] = image[cursor + 11];
                    address_bytes[5] = image[cursor + 12];
                } else {
                    unsigned crc = 0xffff;
                    const auto feed = [&crc](unsigned byte) {
                        crc ^= byte << 8;
                        for (unsigned bit = 0; bit < 8; ++bit) crc = ((crc << 1) ^ ((crc & 0x8000) ? 0x1021 : 0)) & 0xffff;
                    };
                    if (mfm) for (unsigned mark = 0; mark < 3; ++mark) feed(0xa1);
                    feed(0xfe);
                    for (unsigned byte = 0; byte < 4; ++byte) feed(address_bytes[byte]);
                    address_bytes[4] = crc >> 8;
                    address_bytes[5] = crc & 0xff;
                }
                sector = address_bytes[0];
                position = 0;
                remaining = address_bytes.size();
                id_index = (i + 1) % count;
                status = error == 0xa0 ? 0xf7 : 0xff;
                return;
            }
            if (!read_id && address_present && image[cursor] == track &&
                (!(command & 2) || (image[cursor + 1] & 1) == ((command >> 3) & 1)) &&
                image[cursor + 2] == sector && size != 0 && error != 0xf0) {
                if (error == 0xa0) { status = 0xe7; return; }
                const auto size_code = image[cursor + 3];
                // These protected raw D88 records store a longer capture than
                // the sector data consumed by the MZ floppy loader.
                const bool oversized_capture = image[0x1a] != 0 && mfm && error == 0xb0 &&
                    ((size_code == 5 && size == 4096) || (size_code == 7 && size == 16384));
                sector_start = position = cursor + 16;
                bytes_read = 0;
                remaining = sector_size = oversized_capture ? 128u << (size_code & 3) : size;
                status = (error == 0xb0 && !oversized_capture ? 0xf7 : 0xff) &
                    (image[cursor + 7] ? 0xdf : 0xff);
                std::printf("D88 %s Sector C=%u H=%u R=%u offset=%zX size=%u\n",
                    writing()?"Write":"Read",track, head, sector, position, sector_size);
                return;
            }
            cursor += 16 + size;
            if (read_id && i + 1 == count && id_index) {
                cursor = initial;
                id_index = 0;
                i = unsigned(-1);
            }
        }
    }

    const std::vector<std::uint8_t>& image;
    const bool idle_force_type1;
    Writer writer;
    bool write_protected=true;
    std::vector<std::uint8_t> write_buffer;
    unsigned track = 0, cylinder = 0, head = 0, sector = 1, command = 0, id_index = 0;
    unsigned data_register = 0, remaining = 0, status = 0xdb;
    bool multi_read = false, read_id = false, mfm = true, step_in = true;
    std::array<std::uint8_t, 6> address_bytes{};
    std::uint64_t format_end_tick = 0;
    std::uint64_t data_ready_tick = 0, seek_ready_tick = 0, activity_until = 0;
    std::size_t position = 0;
    std::size_t sector_start = 0;
};

