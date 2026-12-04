#include "boot_audio.h"
#include "boot_interrupts.h"

#include <algorithm>
#include <array>
#include <cstdio>

#define CHIPS_IMPL
#include "vendor/chips/z80.h"

static bool check_timer(bool timer_b)
{
    const std::uint8_t timer_register = timer_b ? 0x26 : 0x24;
    const std::uint8_t mode_start = timer_b ? 0x0a : 0x05;
    const std::uint8_t mode_clear = timer_b ? 0x20 : 0x10;
    const unsigned status_bit = timer_b ? 2 : 1;
    // IM2 at 80xx, with the sound interrupt initially masked.
    const std::uint8_t guest[] = {
        0xf3, 0x31, 0x00, 0x90, 0x3e, 0x80, 0xed, 0x47, 0xed, 0x5e,
        0x3e, 0x80, 0xd3, 0xc6, 0x3e, 0xfa, 0xd3, 0xc7,
        0x3e, timer_register, 0xd3, 0xc8, 0x3e, 0xff, 0xd3, 0xc9,
        0x3e, 0x25, 0xd3, 0xc8, 0x3e, 0x03, 0xd3, 0xc9,
        0x3e, 0x27, 0xd3, 0xc8, 0x3e, mode_start, 0xd3, 0xc9,
        0xfb, 0x06, 0xf0, 0x10, 0xfe, // EI; delay while still masked
        0x06, 0x40, 0x10, 0xfe,       // Allow Timer B to expire at 2 MHz.
        0x3e, 0x08, 0xd3, 0xc6, 0x76, // enable sound IRQ; HALT
    };
    // Observe status, clear and stop the timer, then return.
    const std::uint8_t handler[] = {
        0xdb, 0xc8, 0x32, 0x00, 0x91,
        0x3e, 0x27, 0xd3, 0xc8, 0x3e, mode_clear, 0xd3, 0xc9, 0xfb, 0xed, 0x4d,
    };
    std::array<std::uint8_t, 65536> memory{};
    std::copy(std::begin(guest), std::end(guest), memory.begin());
    std::copy(std::begin(handler), std::end(handler), memory.begin() + 0x8200);
    memory[0x80fb] = 0x82;
    BootAudio audio(false);
    BootInterrupts interrupts;
    z80_t cpu{};
    auto pins = z80_init(&cpu);
    unsigned acknowledgements = 0;
    bool masked_irq = false;
    for (unsigned tick = 0; tick < 6000; ++tick) {
        if (audio.timer_due(tick)) audio.advance(tick);
        if (interrupts.pending(audio.irq_pending())) pins |= Z80_INT;
        else pins &= ~Z80_INT;
        pins = z80_tick(&cpu, pins);
        const unsigned address = Z80_GET_ADDR(pins);
        const unsigned port = address & 255;
        if ((pins & (Z80_IORQ | Z80_M1)) == (Z80_IORQ | Z80_M1)) {
            const auto vector = interrupts.acknowledge(audio.irq_pending());
            if (!masked_irq || vector != 0xfa || ++acknowledgements != 1) return false;
            Z80_SET_DATA(pins, vector);
        } else if (pins & Z80_MREQ) {
            if (pins & Z80_RD) Z80_SET_DATA(pins, memory[address]);
            if (pins & Z80_WR) memory[address] = Z80_GET_DATA(pins);
        } else if (pins & Z80_IORQ) {
            if (port == 0xc8 || port == 0xc9) {
                audio.advance(tick);
                if (pins & Z80_WR) audio.write(port & 1, Z80_GET_DATA(pins));
                if (pins & Z80_RD) Z80_SET_DATA(pins, audio.read(port & 1));
            } else if ((pins & Z80_WR) && port == 0xc6) {
                if (Z80_GET_DATA(pins) == 8) {
                    masked_irq = audio.irq_pending() && !interrupts.pending(true);
                }
                interrupts.select(Z80_GET_DATA(pins));
            } else if ((pins & Z80_WR) && port == 0xc7) {
                interrupts.set_vector(Z80_GET_DATA(pins));
            }
        }
        if ((pins & Z80_RETI) && acknowledgements == 1 && (memory[0x9100] & status_bit) &&
            !audio.irq_pending() && !(audio.read(0) & status_bit)) {
            return true;
        }
    }
    return false;
}

int main()
{
    for (const bool timer_b : {false, true}) {
        if (!check_timer(timer_b)) {
            std::fprintf(stderr, "YM2203 Timer %c did not complete the guest IRQ handler\n",
                timer_b ? 'B' : 'A');
            return 1;
        }
        std::printf("YM2203 Timer %c: masked, IM2 vector FA, status cleared, RETI\n",
            timer_b ? 'B' : 'A');
    }
    return 0;
}
