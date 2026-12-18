#pragma once

#include <algorithm>
#include <array>
#include "devices/sio_mouse.h"
#include <cstdint>
#include <limits>

// SIO channel A byte transport, with channel B's shared interrupt vector.
template<class Transport>
class SerialSio {
public:
    Transport transport;
    bool connected() const { return transport.connected(); }

    SioMouse mouse;
    bool handles(unsigned port) const
    {
        return port == 0xcd || (port & 0xfc) == (setup & 0x80 ? 0xb0 : 0xa0);
    }

    unsigned b_input_clock() const { return 307200u / (1u << (setup & 7)); }
    std::uint64_t b_frame_ticks() const {
        constexpr unsigned divisors[]{1,16,32,64};
        constexpr unsigned sizes[]{5,7,6,8};
        constexpr unsigned half_stops[]{0,2,3,4};
        const auto half_bits = 2 * (1 + (((b_registers[5] >> 5) & 3) ? sizes[(b_registers[5] >> 5) & 3] : b_data_bits) +
            unsigned((b_registers[4] & 1)!=0)) + half_stops[(b_registers[4] >> 2) & 3];
        const auto divisor = 2ull * b_input_clock();
        return (6000000ull * half_bits * divisors[b_registers[4] >> 6] + divisor - 1) / divisor;
    }
    std::uint64_t b_receive_ticks() const {
        constexpr unsigned bits[]{5,7,6,8},divs[]{1,16,32,64},stops[]{0,2,3,4};
        const unsigned half=2*(1+bits[b_registers[3]>>6]+unsigned((b_registers[4]&1)!=0))+stops[(b_registers[4]>>2)&3];
        return (6000000ull*half*divs[b_registers[4]>>6]+2*b_input_clock()-1)/(2*b_input_clock());
    }
    bool b_receive_pending() const {
        const auto mode=b_registers[1]&0x18;
        return (b_registers[3]&1)&&mouse.ready()&&(mode==8?b_rx_first_armed:mode!=0);
    }
    void advance(std::uint64_t tick) {
        if(mouse.selected && (b_registers[3]&1) && mouse.due(tick))mouse.advance(tick,b_receive_ticks(),true);
        if (b_deadline == stopped || tick < b_deadline) return;
        if (b_holding) {
            b_holding = false;
            b_shifting = true;
            b_tx_pending = true;
            b_deadline += b_frame_ticks();
        } else {
            b_shifting = false;
            b_tx_pending = true;
            b_deadline += b_frame_ticks();
        }
    }
    void poll(std::uint64_t tick) { advance(tick); service(tick); }

    bool interrupt_in_service() const { return rx_in_service || b_in_service; }

    bool interrupt_pending() const
    {
        const auto mode = registers[1] & 0x18;
        const bool a = transport_connected && !rx_in_service && rx_ready && (registers[3] & 1) &&
            (mode == 0x08 ? rx_first_armed : mode != 0);
        return a || (!rx_in_service && !b_in_service && (b_receive_pending() || (b_tx_pending && (b_registers[1] & 2))));
    }

    unsigned acknowledge()
    {
        if (!(transport_connected && rx_ready && (registers[1] & 0x18))) {
            const bool receive=b_receive_pending();
            if(receive){if((b_registers[1]&0x18)==8)b_rx_first_armed=false;}else b_tx_pending=false;
            b_in_service=true;
            return vector_mode&4 ? (vector&0xf1)|(receive?4:0) : vector;
        }
        rx_in_service = true;
        if ((registers[1] & 0x18) == 0x08) rx_first_armed = false;
        return receive_vector();
    }

    void reti() { if (rx_in_service) rx_in_service = false; else b_in_service = false; }

    unsigned read(unsigned port, std::uint64_t tick)
    {
        if (port == 0xcd) return 0xff;
        if (port & 2) {
            if (!(port & 1)) {advance(tick);return mouse.read();}
            const auto reg = selected_b;
            selected_b = 0;
            if (reg == 2) {
                if(interrupt_pending()) {
                    if(transport_connected && !rx_in_service && rx_ready && (registers[1]&0x18))return receive_vector();
                    return vector_mode&4 ? (vector&0xf1)|(b_receive_pending()?4:0) : vector;
                }
                return vector_mode&4 ? (vector&0xf1)|6 : vector;
            }
            if(reg==1)return b_shifting||b_holding?0:1;
            return (b_holding?0:4)|(mouse.ready()?1:0);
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
            if (!(port & 1)) {
                advance(tick);
                b_tx_pending = false;
                b_data_bits = (value & 0xe0) == 0 ? 5 : (value & 0xf0) == 0x80 ? 4 :
                    (value & 0xf8) == 0xc0 ? 3 : (value & 0xfc) == 0xe0 ? 2 :
                    (value & 0xfe) == 0xf0 ? 1 : 5;
                if (b_registers[5] & 8) {
                    b_holding = true;
                    if (!b_shifting)
                        b_deadline = tick + (6000000ull + 2 * b_input_clock() - 1) / (2 * b_input_clock());
                }
                return;
            }
            if (selected_b) {
                if(selected_b==5 && (b_registers[5]&0x80) && !(value&0x80)){
                    mouse.request(tick,b_receive_ticks());b_rx_first_armed=true;
                }
                b_registers[selected_b] = value;
                if (selected_b == 1) vector_mode = value;
                if (selected_b == 2) vector = value;
                selected_b = 0;
            } else {
                if ((value & 0x38) == 0x18) {
                    mouse.clear_packet();b_rx_first_armed=true;
                    b_registers.fill(0);
                    vector_mode = vector = 0;
                    b_tx_pending = b_holding = b_shifting = false;
                    b_deadline = stopped;
                }
                if ((value & 0x38) == 0x20) b_rx_first_armed=true;
                if ((value & 0x38) == 0x28) b_tx_pending = false;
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

    static constexpr auto stopped = std::numeric_limits<std::uint64_t>::max();
    bool b_rx_first_armed=true;
    unsigned b_data_bits = 5;
    std::uint64_t b_deadline = stopped;
    std::array<unsigned,8> b_registers{};
    bool b_tx_pending = false, b_in_service = false, b_holding = false, b_shifting = false;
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
