#pragma once

#include <cstdint>

class BootInterrupts {
public:
    void pit_tick() { pit_pending = true; }
    void crtc_blank_start() { crtc_pending = true; }
    void crtc_blank_end() { crtc_pending = false; }

    void select(std::uint8_t value)
    {
        selection = value;
        display_irq_enabled = (value & 0x08) != 0;
        pit_enabled = (value & 0x04) != 0;
    }

    void set_vector(std::uint8_t value)
    {
        if (selection & 0x80) display_vector = value;
        if (selection & 0x40) pit_vector = value;
    }

    bool pending(bool sound_irq) const { return display_pending(sound_irq) || (pit_pending && pit_enabled); }

    std::uint8_t acknowledge(bool sound_irq)
    {
        if (display_pending(sound_irq)) {
            crtc_pending = false;
            return display_vector;
        }
        if (!pit_pending || !pit_enabled) return 0xff;
        pit_pending = false;
        return pit_vector;
    }

    template<class Archive> void snapshot(Archive& a)
    {
        a(crtc_pending, pit_pending, pit_enabled, display_irq_enabled, selection, display_vector, pit_vector);
    }

private:
    // Preserve the probe's existing YM2203 interrupt route.
    bool display_pending(bool sound_irq) const { return display_irq_enabled && (crtc_pending || sound_irq); }
    bool crtc_pending = false;
    bool pit_pending = false;
    bool pit_enabled = false;
    bool display_irq_enabled = false;
    std::uint8_t selection = 0;
    std::uint8_t display_vector = 0xfa;
    std::uint8_t pit_vector = 0xfc;
};
