#pragma once
#include <cstdint>

enum MzAtariInput : unsigned {
    MzJoyUp = 0x01,
    MzJoyDown = 0x02,
    MzJoyLeft = 0x04,
    MzJoyRight = 0x08,
    MzJoyTriggerA = 0x10,
    MzJoyTriggerB = 0x20,
};

inline std::uint8_t mz_joystick_port(unsigned select, unsigned buttons)
{
    const bool second = (select & 0x40) != 0;
    const auto triggers = select >> (second ? 2 : 0);
    const auto direction_mask = (select & (second ? 0x20 : 0x10)) ? 0 : buttons & 0x0f;
    const auto trigger_mask = ((triggers & 1) << 5) | ((triggers & 2) << 3);
    const auto pressed = ((buttons & 0x10) << 1) | ((buttons & 0x20) >> 1);
    return (0x0f | trigger_mask) & ~(direction_mask | pressed);
}
