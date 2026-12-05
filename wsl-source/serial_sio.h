#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

// SIO channel A byte transport, with channel B's shared interrupt vector.
template<class Transport>
class SerialSio {
public:
    Transport transport;
    bool connected() const { return transport.connected(); }

    bool handles(unsigned port) const
    {
        return port == 0xcd || (port & 0xfc) == (setup & 0x80 ? 0xb0 : 0xa0);
    }

    void poll(std::uint64_t tick) { service(tick); }

    bool interrupt_in_service() const { return transport_connected && rx_in_service; }

    bool interrupt_pending() const
    {
        const auto mode = registers[1] & 0x18;
        return transport_connected && !rx_in_service && rx_ready && (registers[3] & 1) &&
            (mode == 0x08 ? rx_first_armed : mode != 0);
    }

    unsigned acknowledge()
    {
        rx_in_service = true;
        if ((registers[1] & 0x18) == 0x08) rx_first_armed = false;
        return receive_vector();
    }

    void reti() { rx_in_service = false; }

    unsigned read(unsigned port, std::uint64_t tick)
    {
        if (port == 0xcd) return 0xff;
        if (port & 2) {
            if (!(port & 1)) return 0xff;
            const auto reg = selected_b;
            selected_b = 0;
            if (reg == 2) return interrupt_pending() ? receive_vector() :
                (vector_mode & 4 ? (vector & 0xf1) | 0x06 : vector);
            return 0;
        }
        service(tick);
        if (!(port & 1)) {
            if (!rx_ready) return 0;
            rx_ready = false;
            return input;
        }
        const unsigned reg = selected;
        selected = 0;
        if (reg == 1) return errors | (transport.writable() ? 1 : 0);
        if (reg != 0) return 0;
        const auto modem = transport.signals();
        return (rx_ready ? 1 : 0) | (interrupt_pending() ? 2 : 0) | (transport.writable() ? 4 : 0) |
            (modem & 1 ? 8 : 0) | (modem & 2 ? 0x20 : 0) |
            (break_detected ? 0x80 : 0);
    }

    void write(unsigned port, unsigned value, std::uint64_t tick)
    {
        if (port == 0xcd) {
            setup = value;
            configured = false;
            return;
        }
        if (port & 2) {
            if (!(port & 1)) return;
            if (selected_b) {
                if (selected_b == 1) vector_mode = value;
                if (selected_b == 2) vector = value;
                selected_b = 0;
            } else {
                if ((value & 0x38) == 0x18) vector_mode = vector = 0;
                selected_b = value & 7;
            }
            return;
        }
        if (port & 1) {
            if (selected) {
                if (registers[selected] != value && (selected == 3 || selected == 4 || selected == 5))
                    configured = false;
                if (selected == 1 && (registers[1] & 0x18) != (value & 0x18))
                    rx_first_armed = true;
                registers[selected] = value;
                selected = 0;
            } else {
                switch (value & 0x38) {
                case 0x10: break_detected = false; break; // Reset external/status.
                case 0x18: reset_channel(); return;
                case 0x20: rx_first_armed = true; break;
                case 0x38: reti(); break;
                case 0x30: errors = 0; break; // Error reset.
                }
                selected = value & 7;
            }
            return;
        }
        service(tick);
        if (!configured || !(registers[5] & 8) || !transport.writable()) return;
        transport.send(value & 255);
    }

private:
    unsigned receive_vector() const
    {
        const unsigned special_errors = (registers[1] & 0x18) == 0x10 ? 0x70 : 0x60;
        return vector_mode & 4 ? (vector & 0xf1) | (errors & special_errors ? 0x0e : 0x0c) : vector;
    }

    void reset_channel()
    {
        registers.fill(0);
        rx_in_service = false;
        rx_first_armed = true;
        selected = errors = 0;
        configured = rx_ready = break_detected = false;
        next_rx_tick = 0;
        transport.clear_receive();
    }

    bool configure()
    {
        const auto framing = registers[4];
        const auto stops = (framing >> 2) & 3;
        if (!stops) return false; // Synchronous SIO modes cannot use this byte transport.
        constexpr std::array clock_divisors{1u, 16u, 32u, 64u};
        constexpr std::array byte_sizes{5u, 7u, 6u, 8u};
        const auto tx_bits = byte_sizes[(registers[5] >> 5) & 3];
        const auto rx_bits = byte_sizes[(registers[3] >> 6) & 3];
        const auto baud = 307200u / (1u << ((setup >> 3) & 7)) / clock_divisors[framing >> 6];
        const auto bits = (registers[5] & 8) ? tx_bits : rx_bits;
        const auto parity = !(framing & 1) ? 0u : (framing & 2) ? 2u : 1u;
        if (!transport.configure(baud, bits, parity, stops, (registers[3] & 0x20) != 0,
                (registers[5] & 2) != 0, (registers[5] & 0x80) != 0)) return false;
        constexpr unsigned stop_half_bits[] = {0, 2, 3, 4};
        const unsigned frame_half_bits = 2 * (1 + rx_bits + unsigned(parity != 0)) + stop_half_bits[stops];
        const auto divisor = 2ull * baud;
        rx_frame_ticks = (6000000ull * frame_half_bits + divisor - 1) / divisor;
        return true;
    }

    void service(std::uint64_t tick)
    {
        transport_connected = connected();
        const auto generation = transport.generation();
        if (!transport_connected || generation != connection_generation) {
            connection_generation = generation;
            rx_ready = rx_in_service = configured = false;
            next_rx_tick = 0;
            if (!transport_connected) return;
        }
        configured = configure();
        if (!configured || rx_ready || tick < next_rx_tick || !(registers[3] & 1)) return;
        const int value = transport.receive();
        if (value < 0) return;
        input = static_cast<unsigned char>(value);
        rx_ready = true;
        next_rx_tick = tick + rx_frame_ticks;
    }

    bool transport_connected = false;
    unsigned connection_generation = 0;
    std::uint64_t rx_frame_ticks = 0, next_rx_tick = 0;
    std::array<unsigned, 8> registers{};
    unsigned setup = 0, selected = 0, errors = 0;
    unsigned selected_b = 0, vector_mode = 0, vector = 0;
    bool rx_in_service = false, rx_first_armed = true;
    unsigned char input = 0;
    bool rx_ready = false, configured = false, break_detected = false;
};
