#pragma once
#include <cstdint>
#include <cstdio>
#include <string>

// Guest time divided by host time; independent of the selected CPU clock.
class ExecutionRate {
public:
    void presented() { ++drawn; }
    double fps() const { return valid ? display_fps : -1; }
    void reset() { started = valid = false; guest_seconds = 0; drawn = 0; }
    bool frame(std::uint64_t now, std::uint64_t frequency, double seconds, unsigned speed)
    {
        if (!started || speed != target || now < epoch) {
            started = true; valid = false; epoch = now; target = speed; guest_seconds = 0; drawn = 0;
            return false;
        }
        guest_seconds += seconds;
        const auto elapsed = now - epoch;
        if (!frequency || elapsed < frequency) return false;
        display_fps = drawn * double(frequency) / double(elapsed);
        measured = guest_seconds * double(frequency) / double(elapsed);
        valid = true; epoch = now; guest_seconds = 0; drawn = 0;
        return true;
    }
    double multiplier() const { return measured; }
    double achievement() const { return target ? measured * 10000.0 / target : 0; }
    bool available() const { return valid; }
    std::string label(unsigned speed) const
    {
        if (!valid) return speed ? "達成率 --" : "実測 --";
        char text[64];
        if (speed) std::snprintf(text, sizeof(text), "達成率 %.0f%%", achievement());
        else std::snprintf(text, sizeof(text), "実測 x%.2f", measured);
        return text;
    }
private:
    bool started = false, valid = false;
    double display_fps = 0;
    unsigned drawn = 0;
    unsigned target = 100;
    std::uint64_t epoch = 0;
    double guest_seconds = 0, measured = 0;
};
