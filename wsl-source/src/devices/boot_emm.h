#pragma once

#include <cstdint>
#include <vector>

class BootEmm {
public:
    explicit BootEmm(unsigned kib) { ipl_reset(kib); }

    // New allocation and explicit initialization share the same empty-disk format.
    // Ordinary RESET/IPL RESET deliberately do not call this for unchanged capacity.
    void initialize(unsigned kib)
    {
        bytes.assign(kib * 1024u, 0);
        if (kib == 640 || kib == 1024) {
            const bool large = kib == 1024;
            auto* map = bytes.data() + 0xf00;
            map[0] = large ? 1 : 0;
            map[1] = map[2] = large ? 6 : 24;
            map[5] = large ? 4 : 5;
            map[255] = large ? 3 : 1;
            bytes[0x1000] = 0x80; // end of empty root directory
        }
        block = 0;
        accessed = false;
    }

    void ipl_reset(unsigned kib)
    {
        if (bytes.size() != kib * 1024u) initialize(kib);
        block = 0;
        accessed = false;
    }

    bool expanded() const { return bytes.size() == 1024u * 1024; }

    // State restore provides its own filesystem, including unformatted images.
    void set_capacity(unsigned kib) { bytes.resize(kib * 1024); }

    void select(std::uint16_t port, std::uint8_t value)
    {
        block = ((port >> 8) & 0x0f) << 16 | unsigned(value) << 8;
    }

    std::uint8_t read(std::uint16_t port)
    {
        const auto address = block | (port >> 8);
        if (address >= bytes.size()) return 0xff;
        accessed = true;
        return bytes[address];
    }

    void write(std::uint16_t port, std::uint8_t value)
    {
        const auto address = block | (port >> 8);
        if (address >= bytes.size()) return;
        bytes[address] = value;
        accessed = true;
    }

    bool take_activity()
    {
        const bool result = accessed;
        accessed = false;
        return result;
    }

    static constexpr std::size_t standard_bytes = 640 * 1024;
    std::uint8_t* standard_data() { return bytes.data(); }

    template<class Archive> void snapshot(Archive& a, bool preserve_standard = false)
    {
        a(block);
        a.require(block < 0x100000 && (block & 255) == 0);
        if (preserve_standard) {
            std::vector<std::uint8_t> omitted(standard_bytes);
            a.bytes(omitted.data(), omitted.size());
            a.bytes(bytes.data() + standard_bytes, bytes.size() - standard_bytes);
        } else a.bytes(bytes.data(), bytes.size());
    }

private:
    std::vector<std::uint8_t> bytes;
    unsigned block = 0;
    bool accessed = false;
};
