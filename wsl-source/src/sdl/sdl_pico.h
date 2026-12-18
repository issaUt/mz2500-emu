#pragma once
#include "pico_core.h"
#include "file/profile.h"
#include "file/host_channel.h"
#include "file/host_launch.h"
#include "file/readonly_bridge.h"
#include "midi/runtime.h"
#include "midi/control_owner.h"
#include "link_control.h"
#include <random>
#include <cstdio>
#include <vector>

class SdlPico {
public:
    SdlPico(const std::string& folder, bool host_enabled, bool midi_enabled)
    {
        using namespace mzpico;
        const auto helper = midi_host::environment("MZ2500_FILE_HELPER");
        const auto midi_helper = midi_host::environment("MZ2500_MIDI_HELPER");
        unsigned mask = 0;
        if (host_enabled && !helper.empty()) {
            const auto base = midi_host::executable_directory();
            const auto args = folder.empty()
                ? file::host_base_arguments(helper, midi_host::helper_file_path(helper, base.c_str()))
                : file::host_arguments(helper, midi_host::helper_file_path(helper, folder.c_str()), false);
            if (file_channel.start(args)) mask |= file::ReadonlyFile;
        }
        if (midi_enabled && !midi_helper.empty()) {
            const auto& host = midi_host::selection(1, 0, "", 100, 0);
            if (midi.open_native(1, host.arguments, host.profile, host.delay)) mask |= file::Midi;
        }
        if (!mask) return;
        const auto seed = (std::random_device{}() & 0x7fffffffu) + 1u;
        for (unsigned slot = 0; slot < 2; ++slot) {
            if (!(file::transport_mask(mask) & (1u << slot))) continue;
            auto config = file::profile(mask, slot, false, true);
            config.epoch_seed = seed;
            config.transfer_delay_us = 10;
            config.job_timeout_us = 1000000;
            config.device_control = [this, slot](const control::Bytes& bytes) { return manage(slot, bytes); };
            bus.enable(slot, config);
            reset_backend(slot);
        }
    }

    bool handles(unsigned port)
    {
        return (port & 0xe8) == 0x80 && bus.device((port >> 4) & 1);
    }
    bool has_midi() { return bus.device(1) != nullptr; }

    const char* state_busy_reason()
    {
        if (auto* device = bus.device(0); device &&
            (device->state_transfer_pending(0x4649) || file_bridge.busy() || file_link.blocked()))
            return "PICO FILE transfer in progress.";
        if (auto* device = bus.device(1); device &&
            (device->state_transfer_pending(0x4d49) || midi.pending() || midi.reserved() ||
                (device->midi_batch() && device->midi_batch()->pending())))
            return "PICO MIDI data is sending or queued.";
        return nullptr;
    }

    void reset_for_state_load()
    {
        if (auto* device = bus.device(0); device && device->reset()) {
            file_bridge.reset();
            file_channel.reset_management(device->epoch());
        }
        if (auto* device = bus.device(1); device && device->reset()) {
            midi.reset_session(device->epoch());
            midi_control.reset();
            if (auto* batch = device->midi_batch()) generation = batch->generation();
        }
    }

    std::vector<std::string> debugger_status(bool file_enabled, bool midi_enabled)
    {
        using namespace mzpico::control;
        constexpr const char* states[]{"Disabled", "Not started", "Starting", "Ready", "Retiring", "Failed", "Stopped"};
        constexpr const char* stages[]{"-", "thread", "pipe", "spawn", "handshake", "read", "write", "protocol", "retire", "timeout"};
        std::vector<std::string> lines;
        const auto append = [&](const char* name, bool enabled, unsigned slot, const auto& channel, unsigned service) {
            const auto* device = bus.device(slot);
            if (!device) {
                lines.push_back(std::string(name) + (enabled ? ": no helper configured/available" : ": disabled"));
                return;
            }
            LinkSnapshot state;
            if (!channel.snapshot(state)) {
                lines.push_back(std::string(name) + ": status busy");
                return;
            }
            char line[90];
            std::snprintf(line, sizeof(line), "%s: %s   stage: %s   jobs: %u   attempt: %u", name,
                state.state < std::size(states) ? states[state.state] : "?",
                state.stage < std::size(stages) ? stages[state.stage] : "?",
                unsigned(device->job_count(service)), unsigned(state.attempt));
            lines.emplace_back(line);
            if (state.details & NativeErrorValid) lines.emplace_back("  OS error: " + std::to_string(state.error));
            if (state.details & ExitCodeValid) lines.emplace_back("  Helper exit code: " + std::to_string(state.exit_code));
        };
        append("PICO FILE", file_enabled, 0, file_channel, 0x4649);
        append("PICO MIDI", midi_enabled, 1, midi, 0x4d49);
        if (bus.device(1)) {
            lines.emplace_back("  MIDI port: " + std::to_string(midi_link.settings().port) +
                "   delay: " + std::to_string(midi_link.settings().delay) +
                " ms   queued: " + std::to_string(midi.pending()));
        }
        return lines;
    }


    void pump(uint64_t now)
    {
        using namespace mzpico;
        auto* midi_device = bus.device(1);
        auto* batch = midi_device ? midi_device->midi_batch() : nullptr;
        if (batch) batch->legacy_pending(midi.pending() != 0);
        bus.advance_to(now);
        if (auto* device = bus.device(0)) file_bridge.poll(*device);
        if (!midi_device) return;
        if (batch && generation != batch->generation()) {
            midi.reset_session();
            generation = batch->generation();
        }
        midi.poll();
        if (batch && !midi_control.blocked() && !midi_link.blocked()) {
            batch->connection(midi.connected());
            batch->legacy_pending(midi.pending() != 0);
            midi.pump_batch(*batch, 8);
        }
        midi_host::Completion completion;
        while (midi.completion(completion)) midi_host::complete_on_owner(bus, completion);
        Request request;
        if (midi_device->take_pending(0x4d49, request)) {
            uint16_t error = midi_host::full_result;
            if (midi_control.blocked() || midi_link.blocked() || !midi.enqueue(request, error))
                midi_device->complete(request.ticket, error, {});
        }
    }

    uint8_t read(unsigned port, uint64_t now)
    {
        pump(now);
        return bus.read_io8(port, now);
    }
    void write(unsigned port, uint8_t value, uint64_t now)
    {
        pump(now);
        bus.write_io8(port, value, now);
        if ((port & 7) == 1 && value == mzpico::Reset) reset_backend((port >> 4) & 1);
    }

private:
    mzpico::control::Bytes manage(unsigned slot, const mzpico::control::Bytes& bytes)
    {
        using namespace mzpico::control;
        auto* device = bus.device(slot);
        if (slot == 0) return file_link.manage(file_channel, bytes, CanLog | CanFileConfig,
            device->job_count(0x4649) != 0,
            [&](const Bytes& request) { return file_channel.manage(request); }, [] {});
        auto* batch = device->midi_batch();
        auto reply = midi_link.manage(midi, bytes, CanList | CanSelect | CanLog,
            (batch && batch->pending()) || device->job_count(0x4d49) != 0,
            [&](const Bytes& request) { return midi_control.manage(*device, midi, generation, request); },
            [&] { if (batch) { batch->connection(false); generation = batch->generation(); } });
        Request decoded;
        if (decode(bytes, decoded) && decoded.operation == ConfigGet && get(reply, 12, 2) == Ok && batch)
            put(reply, 28, batch->generation(), 4);
        return reply;
    }
    void reset_backend(unsigned slot)
    {
        auto* device = bus.device(slot);
        if (slot == 0) {
            file_link.reset(0);
            file_channel.remember(file_link.settings());
            file_bridge.reset();
            file_channel.reset_management(device->epoch());
            return;
        }
        midi_link.reset(100);
        midi.remember(midi_link.settings());
        midi.reset_session(device->epoch());
        midi_control.reset();
        if (auto* batch = device->midi_batch()) generation = batch->generation();
    }
    mzpico::Bus bus;
    mzpico::midi_host::Route midi;
    mzpico::midi_host::ControlOwner midi_control;
    mzpico::control::LinkControl midi_link{100}, file_link{0};
    mzpico::file::HostChannel file_channel;
    mzpico::file::ReadonlyBridge<mzpico::file::HostChannel> file_bridge{file_channel};
    uint32_t generation = 1;
};

