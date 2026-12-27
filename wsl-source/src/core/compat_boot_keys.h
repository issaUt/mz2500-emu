#pragma once
#include "core/ipl_revision.h"
#include <array>

// IPL_COMPAT announced this keyboard-selection protocol in 0.1.632.
// This is a feature-level check, not a filename or hash check.
inline bool has_compat_boot_keys(const std::uint8_t* rom, std::size_t size)
{
    const auto label = ipl_revision(rom, size);
    if (label.empty()) return false;
    if (label.compare(0, 12, "IPL_COMPAT r") == 0)
        return std::stoul(label.substr(12)) >= 632;
    const auto* field = rom + 0x7fe0;
    const unsigned revision = field[12] | (unsigned(field[13]) << 8);
    return field[10] > 0 || field[11] > 1 || (field[11] == 1 && revision >= 632);
}

class CompatBootKeys {
public:
    enum Target : unsigned { Auto, Hdd, Menu, Floppy };
    static constexpr std::uint64_t deadline = 6000000; // reference ticks, one second
    CompatBootKeys(bool supported, unsigned saved, int once)
        : enabled(supported), target(once >= 0 && once <= 3 ? unsigned(once) : saved <= 3 ? saved : Auto) {}
    bool active() const { return enabled; }
    void cancel() { enabled = false; }

    // physical: H=1, SPACE=2, F=4, sampled independently of UI focus changes.
    std::uint8_t read(unsigned column, std::uint8_t value, unsigned physical,
        bool executing_ipl, std::uint64_t tick)
    {
        if (!enabled) return value;
        if (tick >= deadline) { cancel(); return value; }
        if (!executing_ipl) return value;
        constexpr std::array<unsigned,3> columns{0x55,0x53,0x54};
        constexpr std::array<unsigned,3> masks{1,2,0x40};
        if (column != columns[stage]) {
            if (stage) cancel();
            return value;
        }
        manual = manual || physical != 0;
        if (physical & (1u << stage)) value &= ~masks[stage];
        if (!(value & masks[stage])) { cancel(); return value; }
        if (!manual && target == stage + 1) {
            value &= ~masks[stage];
            cancel(); // only this read; never leave a generated key held
        }
        if (++stage == 3) cancel();
        return value;
    }
private:
    bool enabled = false, manual = false;
    unsigned target = Auto, stage = 0;
};
