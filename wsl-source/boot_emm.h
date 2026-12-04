#pragma once

#include <cstdint>
#include <vector>

class BootEmm {
public:
    explicit BootEmm(unsigned kib) : bytes(kib * 1024) {}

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
