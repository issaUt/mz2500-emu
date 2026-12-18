#pragma once
#include "control_backend.h"
#include "file/profile.h"
#include "link_status.h"
#include "midi_message.h"
#include <emscripten.h>
#include <optional>

EM_JS(int, web_pico_enabled, (int service), {
    return Module.pico?.enabled(service) ? 1 : 0;
});
EM_JS(void, web_file_reset, (), { Module.pico.resetFile(); });
EM_JS(int, web_file_mode, (int mode), { return Module.pico.fileMode(mode); });
EM_JS(unsigned, web_file_name, (uint8_t* data, unsigned capacity), {
    const bytes = Module.pico.fileName();
    if (bytes.length > capacity) return 0;
    HEAPU8.set(bytes, data);
    return bytes.length;
});
EM_JS(void, web_file_submit, (int op, const uint8_t* data, unsigned size), {
    Module.pico.submitFile(op, HEAPU8.slice(data, data + size));
});
EM_JS(int, web_file_result, (uint8_t* data, unsigned capacity, uint16_t* status), {
    const reply = Module.pico.takeFile();
    if (!reply) return -1;
    if (reply.bytes.length > capacity) { HEAPU16[status >> 1] = 11; return 0; }
    HEAPU16[status >> 1] = reply.status;
    HEAPU8.set(reply.bytes, data);
    return reply.bytes.length;
});
EM_JS(int, web_midi_name, (unsigned index, char* text, unsigned capacity), {
    const name = Module.pico.midiName(index);
    if (name === undefined) return 0;
    Module.stringToUTF8(name, text, capacity);
    return 1;
});
EM_JS(int, web_midi_select, (unsigned index), { return Module.pico.selectMidi(index) ? 1 : 0; });
EM_JS(int, web_midi_ready, (), { return Module.pico.midiReady() ? 1 : 0; });
EM_JS(int, web_midi_send, (const uint8_t* data, unsigned size, unsigned delay), {
    return Module.pico.sendMidi(HEAPU8.slice(data, data + size), delay) ? 1 : 0;
});
EM_JS(int, web_midi_pending, (), { return Module.pico.midiPending() ? 1 : 0; });
EM_JS(void, web_midi_panic, (), { Module.pico.panicMidi(); });

class SdlPico {
    mzpico::Bus bus;
    std::optional<mzpico::Request> file_request;
    unsigned delay = 0;
    uint32_t midi_generation = 0;
    mzpico::control::Backend midi_control;
    std::array<mzpico::control::Cache, 2> link_control;
    std::array<bool, 2> connected{true, true};

public:
    SdlPico(const std::string&, bool host_enabled, bool midi_enabled)
        : midi_control(0x4d49, midi_hooks())
    {
        using namespace mzpico;
        const unsigned mask = (host_enabled && web_pico_enabled(0) ? file::ReadonlyFile : 0)
            | (midi_enabled && web_pico_enabled(1) ? file::Midi : 0);
        for (unsigned slot = 0; slot < 2; ++slot) {
            if (!(file::transport_mask(mask) & (1u << slot))) continue;
            auto config = file::profile(mask, slot, false, true);
            config.transfer_delay_us = 10;
            config.job_timeout_us = 1000000;
            config.device_control = [this, slot](const control::Bytes& bytes) {
                return manage(slot, bytes);
            };
            bus.enable(slot, config);
            reset_backend(slot);
        }
    }

    ~SdlPico() { if (has_midi()) web_midi_panic(); }
    bool handles(unsigned port) { return (port & 0xe8) == 0x80 && bus.device((port >> 4) & 1); }
    bool has_midi() { return bus.device(1) != nullptr; }

    const char* state_busy_reason()
    {
        if (auto* device = bus.device(0); device && (file_request || device->state_transfer_pending(0x4649)))
            return "PICO FILE transfer in progress.";
        if (auto* device = bus.device(1); device && (device->state_transfer_pending(0x4d49) ||
            (device->midi_batch() && device->midi_batch()->pending()) || web_midi_pending()))
            return "PICO MIDI data is sending or queued.";
        return nullptr;
    }

    void reset_for_state_load()
    {
        for (unsigned slot = 0; slot < 2; ++slot) {
            if (auto* device = bus.device(slot); device && device->reset()) {
                link_control[slot].reset(device->epoch());
                reset_backend(slot);
            }
        }
    }

    void pump(uint64_t now) {
        bus.advance_to(now);
        if (auto* device = bus.device(0)) pump_file(*device);
        if (auto* device = bus.device(1)) pump_midi(*device);
    }
    uint8_t read(unsigned port, uint64_t now) { pump(now); return bus.read_io8(port, now); }
    void write(unsigned port, uint8_t value, uint64_t now) {
        pump(now);
        bus.write_io8(port, value, now);
        if ((port & 7) == 1 && value == mzpico::Reset) reset_backend((port >> 4) & 1);
    }

private:
    mzpico::control::Bytes manage(unsigned slot, const mzpico::control::Bytes& bytes) {
        using namespace mzpico::control;
        return link_control[slot].transact(bytes, [&](const Request& request, const Bytes& command) {
            if (request.target != (slot == 0 ? 0x4649 : 0x4d49)) return response(command, Unsupported);
            const bool ready = connected[slot] && (slot == 0 || web_midi_ready());
            if (request.operation == Status) {
                if (request.owner || request.token || request.arg0 || request.arg1) return response(command, BadRequest);
                auto reply = slot == 0 ? response(command, Ok, ready ? BackendReady : 0) : midi_control.transact(command);
                put(reply, 20, link_control[slot].highwater(), 4);
                return reply;
            }
            if (request.operation == Caps) {
                const auto features = CanTransportStatus | CanReconnect | CanEnsureStarted | CanStop
                    | (slot == 0 ? CanFileConfig : CanList | CanSelect);
                return response(command, Ok, ready ? BackendReady : 0, 0, features, 32, max_name_size);
            }
            if (request.operation >= TransportStatus && request.operation <= Stop) {
                if (request.owner || request.token || request.arg0 || request.arg1) return response(command, BadRequest);
                if (request.operation != TransportStatus) {
                    connected[slot] = request.operation != Stop;
                    if (request.operation != EnsureStarted) {
                        if (slot == 0) { file_request.reset(); web_file_reset(); }
                        else { web_midi_panic(); bus.device(1)->midi_batch()->connection(false); }
                    }
                }
                LinkSnapshot state;
                const bool active = connected[slot] && (slot == 0 || web_midi_ready());
                state.state = active ? Ready : connected[slot] ? NotStarted : Stopped;
                state.generation = slot == 1 ? bus.device(1)->midi_batch()->generation() : bus.device(0)->epoch();
                return link_response(command, Ok, state, active ? BackendReady : 0);
            }
            if (slot == 1) return midi_control.transact(command);
            if (request.operation == FileConfigApply) {
                // Browser folder selection stays under the user's control.
                if (!request.owner || request.arg1 || request.arg0 > 1) return response(command, BadRequest);
                if (request.token) return response(command, StaleToken);
                if (!ready) return response(command, BackendDown);
                if (file_request || bus.device(0)->job_count(0x4649)) return response(command, Busy);
                const int mode = web_file_mode(request.arg0);
                if (mode < 0) return response(command, mode == -1 ? PathDenied : Busy);
                return response(command, Ok, BackendReady, bus.device(0)->epoch(), 2u | unsigned(mode));
            }
            if (request.operation != FileConfigRead) return response(command, Unsupported);
            if (request.owner || request.arg1 > 1 || (request.arg0 && !request.token)) return response(command, BadRequest);
            const auto generation = bus.device(0)->epoch();
            if (request.token && request.token != generation) return response(command, StaleSnapshot);
            std::array<uint8_t, 1024> name{};
            const auto size = web_file_name(name.data(), name.size());
            if (request.arg0 > size) return response(command, BadRequest);
            const auto end = (std::min)(size, unsigned(request.arg0) + max_name_size);
            const bool more = end < size;
            return response(command, Ok, uint8_t(BackendReady | (more ? More : 0)), generation,
                2u | unsigned(web_file_mode(-1)) | (request.arg1 ? 4u : 0u), size, more ? end : UINT32_MAX,
                Bytes(name.begin() + request.arg0, name.begin() + end));
        });
    }

    mzpico::control::Hooks midi_hooks() {
        using namespace mzpico::control;
        Hooks hooks;
        hooks.list = [] {
            std::vector<Destination> result;
            char name[256];
            for (uint16_t i = 0; i < 32 && web_midi_name(i, name, sizeof(name)); ++i) result.push_back({i, name});
            return result;
        };
        hooks.select = [](uint16_t port) { return web_midi_select(port) ? Ok : NoPort; };
        hooks.idle = [this] { auto* device = bus.device(1); return !device || !device->midi_batch()->pending(); };
        hooks.ready = [] { return web_midi_ready() != 0; };
        hooks.generation = [this] { return bus.device(1)->midi_batch()->generation(); };
        hooks.delay = [this] { return delay; };
        hooks.set_delay = [this](uint16_t value) { delay = value; return Ok; };
        return hooks;
    }

    void reset_backend(unsigned slot) {
        if (slot == 0) { file_request.reset(); web_file_reset(); return; }
        web_midi_panic();
        midi_control.reset(bus.device(1)->epoch());
        midi_generation = bus.device(1)->midi_batch()->generation();
    }

    void pump_file(mzpico::Core& device) {
        if (!connected[0]) return;
        if (file_request && !device.running(file_request->ticket)) reset_backend(0);
        if (file_request) {
            std::array<uint8_t, 512> reply{};
            uint16_t status = 0;
            const int size = web_file_result(reply.data(), reply.size(), &status);
            if (size >= 0) {
                device.complete(file_request->ticket, status, {reply.begin(), reply.begin() + size});
                file_request.reset();
            }
        }
        mzpico::Request request;
        if (!file_request && device.take_pending(mzpico::file::service, request)) {
            file_request = std::move(request);
            web_file_submit(file_request->operation, file_request->payload.data(), file_request->payload.size());
        }
    }

    void pump_midi(mzpico::Core& device) {
        auto& batch = *device.midi_batch();
        if (midi_generation != batch.generation()) { web_midi_panic(); midi_generation = batch.generation(); }
        batch.connection(connected[1] && web_midi_ready());
        const uint8_t* bytes;
        unsigned size;
        for (unsigned i = 0; i < 8 && batch.front(bytes, size); ++i) {
            if (size < 3 || !web_midi_send(bytes + 2, size - 2, delay)) { batch.connection(false); break; }
            batch.sent(size);
        }
        mzpico::Request request;
        if (!device.take_pending(0x4d49, request)) return;
        const auto& data = request.payload;
        const uint16_t status = request.operation != 1 ? 0x8104
            : !mzpico::valid_midi_message(data.data(), data.size()) ? 0x8103
            : !connected[1] || !web_midi_ready() ? 0x8101
            : web_midi_send(data.data(), data.size(), delay) ? 0x0100 : 0x8105;
        device.complete(request.ticket, status, {});
    }
};
