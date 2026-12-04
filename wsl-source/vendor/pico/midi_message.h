#ifndef MZPICO_MIDI_MESSAGE_H
#define MZPICO_MIDI_MESSAGE_H
#include <cstddef>
#include <cstdint>
namespace mzpico {
// Bounded first stage: complete SysEx only, no F7 escape/continuation packets.
// 31 bytes fits the existing MZ request (42 bytes including batch framing).
constexpr unsigned midi_max_sysex = 31;
inline bool valid_midi_message(const uint8_t* p, std::size_t n) {
    if(!n) return false;
    if(p[0] == 0xf0) {
        if(n < 2 || n > midi_max_sysex || p[n-1] != 0xf7) return false;
        for(std::size_t i=1;i+1<n;++i) if(p[i] > 127) return false;
        return true;
    }
    if(p[0] < 0x80 || p[0] >= 0xf0) return false;
    const auto kind = p[0] & 0xf0;
    if(n != std::size_t(kind == 0xc0 || kind == 0xd0 ? 2 : 3)) return false;
    for(std::size_t i=1;i<n;++i) if(p[i] > 127) return false;
    return true;
}
}
#endif
