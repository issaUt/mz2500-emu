#ifndef MZ2500_FILE_READONLY_PROFILE_H
#define MZ2500_FILE_READONLY_PROFILE_H
#include "../pico_core.h"
#include "readonly_constants.h"
#include <algorithm>
#include <stdexcept>

namespace mzpico { namespace file {
enum LogicalService : unsigned { Float = 1, Midi = 2, ReadonlyFile = 4 };
inline unsigned transport_mask(unsigned logical) {
    return ((logical & (Float | ReadonlyFile)) ? 1u : 0u) | ((logical & Midi) ? 2u : 0u);
}
// Caller attaches the existing arithmetic handler, timing and epoch seed.
inline Config profile(unsigned logical, unsigned endpoint, bool qt_legacy_midi0, bool batch) {
    if(endpoint > 1 || !(transport_mask(logical) & (1u << endpoint)))
        throw std::invalid_argument("inactive FILE profile endpoint");
    Config c;
    c.services = {{0x7f01,2}, {0x7f02,2}};
    const bool legacy_midi = endpoint == 1 || (qt_legacy_midi0 && (logical & Float));
    if(legacy_midi) { c.services.push_back({0x4d49,8,false}); c.midi_batch = batch; }
    if(endpoint == 0 && (logical & Float)) c.services.push_back({0x4650,4,false});
    if(endpoint == 0 && (logical & ReadonlyFile)) {
        c.service_state = true;
        c.file_stream = true;
        c.frame_capacity = 1024;
        // Host/SD file sync may exceed the arithmetic/MIDI one-second budget.
        c.services.push_back({service,1,false,30000000});
        std::size_t reserved = 0;
        for(const auto& spec : c.services) reserved += spec.slot_capacity;
        c.job_capacity = (std::max)(c.job_capacity,reserved);
    }
    return c;
}
}}
#endif
