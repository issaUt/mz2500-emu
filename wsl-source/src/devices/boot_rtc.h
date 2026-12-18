#pragma once

#include <array>
#include <cstdint>
#include <ctime>

class BootRtc {
public:
    explicit BootRtc(unsigned cpu_hz) : clocks_per_second(cpu_hz), next_second(cpu_hz)
    {
        registers[0xa] = 1;
        registers[0xd] = 8;
        registers[0xf] = 12;
        refresh();
    }

    std::uint8_t read(unsigned address, std::uint64_t tick)
    {
        advance(tick);
        const auto index = (address >> 8) & 15;
        return index < 13 && !(registers[0xd] & 1) ? digits[index] : registers[index];
    }

    void write(unsigned address, std::uint8_t value, std::uint64_t tick)
    {
        advance(tick);
        const auto index = (address >> 8) & 15;
        value &= 15;
        if (index < 13 && !(registers[0xd] & 1)) {
            digits[index] = value;
            time_written = true;
            next_second = tick + clocks_per_second;
            return;
        }
        const auto previous = registers[index];
        registers[index] = value;
        if (index == 0xd && !(previous & 8) && (value & 8) && time_written) {
            apply_time_write();
        }
        if (index == 0xa && ((previous ^ value) & 1)) refresh();
    }

    template<class Archive> void snapshot(Archive& a)
    {
        a(next_second, clock, digits, registers, time_written);
    }

private:
    void advance(std::uint64_t tick)
    {
        if (tick < next_second) return;
        if (time_written) apply_time_write();
        const auto elapsed = 1 + (tick - next_second) / clocks_per_second;
        clock += static_cast<std::time_t>(elapsed);
        next_second += elapsed * clocks_per_second;
        if (registers[0xd] & 8) refresh();
    }

    void refresh()
    {
        const auto* now = std::localtime(&clock);
        if (!now) return;
        const auto pair = [&](unsigned index, int value) {
            digits[index] = value % 10;
            digits[index + 1] = (value / 10) % 10;
        };
        const bool hour24 = registers[0xa] & 1;
        pair(0, now->tm_sec);
        pair(2, now->tm_min);
        pair(4, hour24 ? now->tm_hour : now->tm_hour % 12);
        if (!hour24 && now->tm_hour >= 12) digits[5] |= 2;
        digits[6] = now->tm_wday;
        pair(7, now->tm_mday);
        pair(9, now->tm_mon + 1);
        pair(11, now->tm_year);
        registers[0xb] = (now->tm_year + 1900) & 3;
    }

    void apply_time_write()
    {
        time_written = false;
        const auto* now = std::localtime(&clock);
        if (!now) return;
        auto updated = *now;
        const auto pair = [&](unsigned index, unsigned mask) {
            return int(digits[index]) + 10 * int(digits[index + 1] & mask);
        };
        updated.tm_sec = pair(0, 7);
        updated.tm_min = pair(2, 7);
        updated.tm_hour = registers[0xa] & 1 ? pair(4, 3) : pair(4, 1) + ((digits[5] & 2) ? 12 : 0);
        updated.tm_mday = pair(7, 3);
        updated.tm_mon = pair(9, 1) - 1;
        updated.tm_year = (now->tm_year / 100) * 100 + pair(11, 15);
        updated.tm_isdst = -1;
        const auto result = std::mktime(&updated);
        if (result != std::time_t(-1)) clock = result;
    }

    const unsigned clocks_per_second;
    std::uint64_t next_second;
    std::time_t clock = std::time(nullptr);
    std::array<std::uint8_t, 13> digits{};
    std::array<std::uint8_t, 16> registers{};
    bool time_written = false;
};
