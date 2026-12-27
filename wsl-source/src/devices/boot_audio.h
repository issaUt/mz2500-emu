#pragma once

#include "ymfm_opn.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <functional>
#include <utility>
#include <vector>

class BootAudio final : public ymfm::ymfm_interface {
public:
    static constexpr unsigned cpu_hz = 6000000;
    static constexpr unsigned chip_hz = 2000000; // CLK2M at the YM2203 input.

    explicit BootAudio(bool capture, bool stereo = false) : capture(capture), stereo(stereo), chip(*this)
    {
        chip.set_fidelity(ymfm::OPN_FIDELITY_MIN);
        chip.reset();
        sample_rate = chip.sample_rate(chip_hz);
    }

    void advance(std::uint64_t tick)
    {
        while (true) {
            const auto timer = deadlines[1] < deadlines[0] ? 1u : 0u;
            if (deadlines[timer] > tick) break;
            generate_until(deadlines[timer]);
            now = deadlines[timer];
            deadlines[timer] = disabled;
            m_engine->engine_timer_expired(timer);
        }
        generate_until(tick);
        now = tick;
    }

    std::uint8_t read(unsigned port) { return chip.read(port); }
    unsigned rate() const { return sample_rate; }
    const std::vector<std::int16_t>& samples() const { return pcm; }
    void clear_samples() { pcm.clear(); }
    void write(unsigned port, std::uint8_t data) { chip.write(port, data); }
    bool irq_pending() const { return irq; }
    bool expanded_palette_selected() const { return expanded_palette; }
    bool mouse_selected() const {return (port_a & 8)!=0;}
    bool floppy_reversed() const { return (port_a & 2) != 0; }
    void set_boot_mode(unsigned mode) { boot_mode = mode; }
    void set_crt_15khz(bool enabled) { crt_15khz = enabled; }
    void set_beeper(bool high, std::uint64_t tick)
    {
        advance(tick);
        beeper_high = high;
    }
    void set_cassette_monitor(std::function<std::array<int, 2>(std::uint64_t)> sample) { cassette_monitor = std::move(sample); }
    void set_volume(unsigned percent) { volume = percent; }
    void set_output_volume(unsigned master, unsigned cassette) {
        master_volume = master;
        cassette_volume = cassette;
    }
    bool timer_due(std::uint64_t tick) const
    {
        return deadlines[0] <= tick || deadlines[1] <= tick;
    }

    bool save(const char* path) const
    {
        std::ofstream file(path, std::ios::binary);
        const auto le = [&](std::uint32_t value, unsigned bytes) {
            for (unsigned i = 0; i < bytes; ++i) {
                file.put(static_cast<char>((value >> (8 * i)) & 255));
            }
        };
        const auto size = static_cast<std::uint32_t>(pcm.size() * 2);
        file.write("RIFF", 4);
        le(36 + size, 4);
        file.write("WAVEfmt ", 8);
        le(16, 4);
        le(1, 2);
        const unsigned channels = stereo ? 2 : 1;
        le(channels, 2);
        le(sample_rate, 4);
        le(sample_rate * channels * 2, 4);
        le(channels * 2, 2);
        le(16, 2);
        file.write("data", 4);
        le(size, 4);
        for (const auto sample : pcm) le(static_cast<std::uint16_t>(sample), 2);
        file.close();
        return static_cast<bool>(file);
    }

    template<class Archive> void snapshot(Archive& a)
    {
        a(beeper_high, beeper_dc, irq, now, busy_until, generated, deadlines, port_a, boot_mode, expanded_palette);
        std::vector<std::uint8_t> registers;
        ymfm::ymfm_saved_state current(registers, true);
        chip.save_restore(current);
        const auto expected = registers.size();
        a.buffer(registers, 4096);
        a.require(registers.size() == expected);
        if (a.reading() && registers.size() == expected) {
            ymfm::ymfm_saved_state restored(registers, false);
            chip.save_restore(restored);
        }
    }

private:
    void generate_until(std::uint64_t tick)
    {
        const auto target = std::uint64_t(tick) * sample_rate / cpu_hz;
        while (generated < target) {
            ymfm::ym2203::output_data output;
            chip.generate(&output);
            if (capture) {
                const int psg = output.data[1] + output.data[2] + output.data[3];
                // Match the FM/PSG balance measured against the Qt build.
                const int beeper = beeper_high ? 1800 : 0;
                beeper_dc += (beeper - beeper_dc) / 128.0;
                const auto sample_tick = ((generated + 1) * cpu_hz + sample_rate - 1) / sample_rate;
                const auto tape = cassette_monitor ? cassette_monitor(sample_tick) : std::array<int, 2>{};
                const int synth = output.data[0] + psg * 335 / 1000 + int(beeper - beeper_dc);
                const auto output_sample = [&](int tape_sample) {
                    // Apply 1.5x gain to the original 1/8 tape mix level.
                    const int tape_level = tape_sample * 3 * int(cassette_volume) / 1600;
                    const int mix = synth + tape_level;
                    const int level = std::clamp(mix * int(volume) / 100, -32768, 32767);
                    return static_cast<std::int16_t>(level * int(master_volume) / 100);
                };
                pcm.push_back(output_sample(tape[0]));
                if (stereo) pcm.push_back(output_sample(tape[1]));
            }
            ++generated;
        }
    }

    static std::uint64_t cpu_clocks(unsigned clocks)
    {
        return (std::uint64_t(clocks) * cpu_hz + chip_hz - 1) / chip_hz;
    }

    void ymfm_set_timer(std::uint32_t timer, std::int32_t clocks) override
    {
        deadlines[timer] = clocks < 0 ? disabled : now + std::max<std::uint64_t>(1, cpu_clocks(clocks));
    }
    void ymfm_set_busy_end(std::uint32_t clocks) override { busy_until = now + cpu_clocks(clocks); }
    bool ymfm_is_busy() override { return now < busy_until; }
    void ymfm_update_irq(bool asserted) override { irq = asserted; }

    std::uint8_t ymfm_external_read(ymfm::access_class type, std::uint32_t address) override
    {
        if (type != ymfm::ACCESS_IO || address != 1) return 0;
        const unsigned switches = boot_mode == 1 ? 0x10 : boot_mode == 2 ? 0x20 : 0;
        return (((port_a & 4) ? 0x3f : 0x37) | (crt_15khz ? 0x40 : 0)) & ~switches;
    }
    void ymfm_external_write(ymfm::access_class type, std::uint32_t address, std::uint8_t value) override
    {
        if (type == ymfm::ACCESS_IO && address == 0) {
            port_a = value;
            expanded_palette = (value & 4) == 0;
        }
    }

    static constexpr auto disabled = UINT64_MAX;
    bool capture;
    const bool stereo;
    bool beeper_high = false;
    unsigned volume = 100;
    unsigned master_volume = 100;
    unsigned cassette_volume = 100;
    double beeper_dc = 0;
    std::function<std::array<int, 2>(std::uint64_t)> cassette_monitor;
    bool irq = false;
    std::uint64_t now = 0, busy_until = 0, generated = 0;
    std::array<std::uint64_t, 2> deadlines{disabled, disabled};
    std::uint8_t port_a = 0;
    unsigned boot_mode = 0;
    bool crt_15khz = false;
    bool expanded_palette = false;
    std::vector<std::int16_t> pcm;
    ymfm::ym2203 chip;
    unsigned sample_rate = 0;
};
