#pragma once

#include <array>
#include <cstdint>
#include <limits>

// IOCS binary mode 2: 31.25 kHz -> channel 0 -> channel 1 -> channel 2.
class BootPit {
public:
    void write(unsigned port, std::uint8_t value, std::uint64_t tick)
    {
        if (port == 0xe7) {
            const unsigned index = value >> 6;
            if (index >= channels.size()) return;
            auto& channel = channels[index];
            const unsigned access = (value >> 4) & 3;
            if (!access) {
                if (!channel.latched) {
                    channel.latch = count(index, tick);
                    channel.latched = true;
                    channel.read_high = false;
                }
                return;
            }
            channel = {};
            channel.access = access;
            channel.mode2 = (value & 0x07) == 0x04;
            channel.mode3 = index == 0 && (value & 0x06) == 0x06 && !(value & 1);
            channel.mode0 = index == 0 && (value & 0x0e) == 0;
            if (index == 0) deadline = stopped;
            return;
        }
        const unsigned index = port - 0xe4;
        auto& channel = channels[index];
        if ((!channel.mode2 && !channel.mode0 && !channel.mode3) || !channel.access) return;
        if (channel.access == 3 && !channel.write_high) {
            channel.low_byte = value;
            channel.write_high = true;
            return;
        }
        unsigned divisor = channel.access == 1 ? value : unsigned(value) << 8;
        if (channel.access == 3) divisor |= channel.low_byte;
        channel.write_high = false;
        channel.reload = divisor ? divisor : 65536u;
        if (channel.mode3) {
            // Count 1 does not produce a valid square wave.
            if (channel.reload == 1) channel.reload = 2;
            if (deadline == stopped) {
                channel.remaining = channel.reload;
                deadline = (tick / cpu_clocks_per_input + 1 + (channel.remaining + 1) / 2) *
                    cpu_clocks_per_input;
            }
            return;
        }
        if (!channel.remaining) channel.remaining = channel.reload;
        if (index == 0 && (channel.mode0 || deadline == stopped)) {
            deadline = (tick / cpu_clocks_per_input + 1 + channel.reload) * cpu_clocks_per_input;
        }
    }

    std::uint8_t read(unsigned port, std::uint64_t tick)
    {
        const unsigned index = port - 0xe4;
        auto& channel = channels[index];
        const auto value = channel.latched ? channel.latch : count(index, tick);
        if (channel.access == 3 && !channel.read_high) {
            channel.read_high = true;
            return value & 0xff;
        }
        channel.latched = false;
        channel.read_high = false;
        return channel.access == 1 ? value & 0xff : (value >> 8) & 0xff;
    }

    bool advance(std::uint64_t tick)
    {
        auto& first = channels[0];
        if (first.mode3) {
            if (tick < deadline) return false;
            first.output_low = !first.output_low;
            first.remaining = first.reload;
            const unsigned phase_clocks = (first.remaining + (first.output_low ? 0 : 1)) / 2;
            deadline += phase_clocks * cpu_clocks_per_input;
            if (first.output_low) clock_cascade();
            return !first.output_low;
        }
        // Mode 2 clocks the cascade on the falling edge, one clock before reload.
        if (first.mode2 && deadline != stopped && tick == deadline - cpu_clocks_per_input)
            clock_cascade();
        if (tick < deadline) return false;
        if (channels[0].mode0) deadline = stopped;
        else deadline += channels[0].reload * cpu_clocks_per_input;
        return true;
    }

    template<class Archive> void snapshot(Archive& a)
    {
        a(deadline);
        for (auto& c : channels) {
            // Existing snapshots use two mutually exclusive mode bits.
            // Both set encodes mode 3. The count's top bit stores its OUT phase.
            bool mode0 = c.mode0 || c.mode3;
            bool mode2 = c.mode2 || c.mode3;
            unsigned remaining = c.remaining | (c.output_low ? saved_low_phase : 0);
            a(c.reload, remaining, c.access, c.low_byte, c.latch, mode0, mode2,
                c.write_high, c.read_high, c.latched);
            if (a.reading()) {
                c.mode3 = mode0 && mode2;
                c.mode0 = mode0 && !c.mode3;
                c.mode2 = mode2 && !c.mode3;
                c.output_low = c.mode3 && (remaining & saved_low_phase);
                c.remaining = remaining & ~saved_low_phase;
            }
        }
    }

private:
    void clock_cascade()
    {
        for (unsigned index = 1; index < channels.size(); ++index) {
            auto& channel = channels[index];
            if (!channel.remaining) break;
            if (--channel.remaining == 0) channel.remaining = channel.reload;
            if (channel.remaining != 1) break;
        }
    }

    unsigned count(unsigned index, std::uint64_t tick) const
    {
        if (index != 0) return channels[index].remaining;
        if (deadline == stopped) return 0;
        const auto remaining = tick < deadline ? (deadline - tick + cpu_clocks_per_input - 1) /
            cpu_clocks_per_input : 0;
        const auto& first = channels[0];
        if (first.mode3) {
            const unsigned length = (first.remaining + (first.output_low ? 0 : 1)) / 2;
            if (remaining >= length) return first.remaining;
            // On the original 8253 an odd count starts with a decrement
            // of 1 in the high phase and 3 in the low phase, then 2 per clock.
            return unsigned(remaining) * 2;
        }
        return remaining > channels[0].reload ? channels[0].reload : remaining;
    }

    struct Channel {
        unsigned reload = 0, remaining = 0, access = 0, low_byte = 0, latch = 0;
        bool mode3 = false, output_low = false;
        bool mode0 = false, mode2 = false, write_high = false, read_high = false, latched = false;
    };
    static constexpr unsigned saved_low_phase = 1u << 31;
    static constexpr unsigned cpu_clocks_per_input = 6000000 / 31250;
    static constexpr auto stopped = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t deadline = stopped;
    std::array<Channel, 3> channels{};
};
