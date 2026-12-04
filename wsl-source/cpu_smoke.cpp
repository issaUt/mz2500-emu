#include <array>
#include <cstdint>
#include <cstdio>

#define CHIPS_IMPL
#include "vendor/chips/z80.h"

class SmokeBus {
public:
    std::array<std::uint8_t, 65536> memory{};
    unsigned output_count = 0;
    std::uint16_t output_port = 0;
    std::uint8_t output_value = 0;

    std::uint64_t service(std::uint64_t pins)
    {
        const auto address = Z80_GET_ADDR(pins);
        if (pins & Z80_MREQ) {
            if (pins & Z80_RD) {
                Z80_SET_DATA(pins, memory[address]);
            } else if (pins & Z80_WR) {
                memory[address] = Z80_GET_DATA(pins);
            }
        } else if ((pins & (Z80_IORQ | Z80_WR)) == (Z80_IORQ | Z80_WR)) {
            ++output_count;
            output_port = address;
            output_value = Z80_GET_DATA(pins);
        }
        return pins;
    }
};

int main()
{
    // LD A,42h; LD (2000h),A; OUT (10h),A; HALT
    SmokeBus bus;
    bus.memory = {0x3e, 0x42, 0x32, 0x00, 0x20, 0xd3, 0x10, 0x76};
    z80_t cpu{};
    auto pins = z80_init(&cpu);

    // The initial tick emits the first fetch; HALT appears 35 clocks later.
    constexpr unsigned halt_tick = 1 + 7 + 13 + 11 + 4;
    for (unsigned clocks = 1; clocks <= 100; ++clocks) {
        pins = bus.service(z80_tick(&cpu, pins));
        if (pins & Z80_HALT) {
            if (clocks != halt_tick || bus.memory[0x2000] != 0x42 ||
                bus.output_count != 1 || bus.output_port != 0x4210 ||
                bus.output_value != 0x42) {
                std::fprintf(stderr, "Unexpected bus result at clock %u\n", clocks);
                return 1;
            }
            std::puts("Z80 smoke test passed: memory write, OUT and HALT");
            return 0;
        }
    }
    std::fputs("Z80 smoke test did not reach HALT\n", stderr);
    return 1;
}
