#include "devices/boot_pit.h"
#include "core/state_archive.h"

#include <cstdio>

static std::uint16_t read_count(BootPit& pit, unsigned channel, unsigned tick)
{
    pit.write(0xe7, channel << 6, tick);
    const auto low = pit.read(0xe4 + channel, tick);
    return low | (pit.read(0xe4 + channel, tick) << 8);
}

int main()
{
    BootPit pit;
    constexpr unsigned divisors[] = {625, 5, 0};
    for (unsigned channel = 0; channel < 3; ++channel) {
        pit.write(0xe7, 0x34 | (channel << 6), 0);
        pit.write(0xe4 + channel, divisors[channel] & 0xff, 0);
        pit.write(0xe4 + channel, divisors[channel] >> 8, 0);
    }

    // Use the IOCS player's compensation for the two mode-2 low pulses.
    // At each 31.25 kHz input tick the composite count must decrease by one.
    std::uint16_t previous = 0;
    constexpr unsigned input_clocks = 192;
    for (unsigned pulse = 1; pulse <= 625 * 12; ++pulse) {
        const auto tick = (pulse + 1) * input_clocks;
        const bool irq = pit.advance(tick);
        const auto fine = read_count(pit, 0, tick);
        const auto middle = read_count(pit, 1, tick);
        const auto high = read_count(pit, 2, tick);
        const auto composite = std::uint16_t(
            (high * 5 + (middle == 1 ? 6 : middle)) * 625 + (fine == 1 ? 626 : fine));
        if ((pulse > 1 && std::uint16_t(previous - composite) != 1) ||
            irq != (pulse % 625 == 0)) {
            std::fprintf(stderr, "PIT discontinuity at input clock %u (%u:%u:%u, IRQ=%d)\n",
                pulse, unsigned(high), unsigned(middle), unsigned(fine), irq);
            return 1;
        }
        previous = composite;
    }

    BootPit one_shot;
    one_shot.write(0xe7, 0x30, 0);
    for (const unsigned start : {0u, 10 * input_clocks}) {
        one_shot.write(0xe4, 3, start);
        one_shot.write(0xe4, 0, start);
        const auto terminal = start + 4 * input_clocks;
        if (one_shot.advance(terminal - 1) || !one_shot.advance(terminal) ||
            one_shot.advance(terminal + 4 * input_clocks)) {
            std::fputs("PIT mode 0 must interrupt once per count load\n", stderr);
            return 1;
        }
    }
    for (const unsigned divisor : {4u, 5u, 0x0823u}) {
        BootPit square;
        square.write(0xe7, 0x74, 0);
        square.write(0xe5, 9, 0);
        square.write(0xe5, 0, 0);
        const auto high = (divisor + 1) / 2;
        square.write(0xe7, 0x36, 0);
        square.write(0xe4, divisor & 255, 0);
        if (square.advance(input_clocks) || read_count(square, 0, input_clocks) != 0)
            return 1;
        square.write(0xe4, divisor >> 8, input_clocks);
        for (unsigned pulse = 0; pulse <= divisor * 3; ++pulse) {
            const auto tick = (pulse + 2) * input_clocks;
            const auto phase = pulse % divisor;
            const auto expected = phase == 0 || phase == high ? divisor
                : 2 * (phase < high ? high - phase : divisor - phase);
            const auto falling_edges = pulse / divisor + unsigned(phase >= high);
            if (square.advance(tick) != (pulse && phase == 0) ||
                read_count(square, 0, tick) != expected ||
                read_count(square, 1, tick) != 9 - falling_edges) {
                std::fprintf(stderr, "PIT mode 3 mismatch (divisor %u, clock %u)\n", divisor, pulse);
                return 1;
            }
            if (pulse == high) {
                std::vector<std::uint8_t> payload;
                StateArchive save(payload, false);
                square.snapshot(save);
                BootPit restored;
                StateArchive restore(payload, true);
                restored.snapshot(restore);
                if (!restore.complete() || read_count(restored, 0, tick) != divisor)
                    return 1;
                square = restored;
            }
        }
    }
}
