#pragma once
#include <SDL.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <limits>
#include <optional>
#include <string>
#include <vector>
#include "devices/mzt_tape.h"

class SdlCassette {
public:
    enum class Transport { Stop, Play, Rewind, FastForward };

    explicit SdlCassette(unsigned clock) : clock(clock) {}

    bool insert(const char* filename)
    {
        auto suffix = std::filesystem::u8path(filename).extension().u8string();
        for (auto& ch : suffix) if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
        if (suffix == ".mzt") {
            std::vector<std::int16_t> replacement;
            mzt_tape::BootRecord first;
            if (!mzt_tape::read(filename, replacement, &first)) return false;
            std::swap(boot_record, first);
            voice.clear();
            mzt = true;
            install(replacement, mzt_tape::sample_rate);
            return true;
        }
        SDL_AudioSpec format{};
        Uint8* bytes = nullptr;
        Uint32 length = 0;
        if (!SDL_LoadWAV(filename, &format, &bytes, &length)) return false;
        const unsigned channels = format.channels == 1 ? 1 : 2;
        auto* stream = SDL_NewAudioStream(format.format, format.channels, format.freq,
            AUDIO_S16SYS, channels, format.freq);
        const bool converted = stream && length <= unsigned(std::numeric_limits<int>::max()) &&
            SDL_AudioStreamPut(stream, bytes, int(length)) == 0 && SDL_AudioStreamFlush(stream) == 0;
        SDL_FreeWAV(bytes);
        const int available = converted ? SDL_AudioStreamAvailable(stream) : 0;
        std::vector<std::int16_t> replacement(available > 0 ? available / 2 : 0);
        const bool ready = !replacement.empty() &&
            SDL_AudioStreamGet(stream, replacement.data(), available) == available;
        if (stream) SDL_FreeAudioStream(stream);
        if (!ready) return false;
        voice.clear();
        if (channels == 2) {
            voice.resize(replacement.size() / 2);
            for (std::size_t i = 0; i < voice.size(); ++i) {
                voice[i] = replacement[2 * i + 1];
                replacement[i] = replacement[2 * i];
            }
            replacement.resize(voice.size());
        }
        mzt = false;
        install(replacement, format.freq);
        return true;
    }

private:
    void install(std::vector<std::int16_t>& replacement, unsigned sample_rate)
    {
        samples.swap(replacement);
        rate = sample_rate;
        find_markers();
        position = 0;
        transport = Transport::Stop;
        signal = false;
        apss_until = 0;
        searching = false;
        manual_target.reset();
    }

public:
    template<class Hash> std::array<std::uint64_t, 3> media_identity(Hash hash) const
    {
        return {rate, hash(reinterpret_cast<const std::uint8_t*>(samples.data()), samples.size() * sizeof(samples[0])),
            hash(reinterpret_cast<const std::uint8_t*>(voice.data()), voice.size() * sizeof(voice[0]))};
    }

    bool inserted() const { return !samples.empty(); }
    bool moving() const { return transport != Transport::Stop; }
    bool playing() const { return transport == Transport::Play; }
    bool load_boot_record(std::vector<std::uint8_t>& ram, std::uint64_t tick)
    {
        if (!playing_mzt() || searching || manual_target || ram.size() < 0x20000) return false;
        advance(tick);
        const auto& h = boot_record.header;
        const auto& body = boot_record.body;
        // Only at the start of the first leader. Nonstandard loads use pulses.
        if (position > std::uint64_t(rate) * clock / 1000 || h[0] != 1 ||
            h[20] || h[21] || h[22] || h[23] || body.empty() || body.size() > 32768 ||
            body.size() != h[18]+256u*h[19] || boot_record.end_sample > samples.size()) return false;
        std::copy(h.begin(), h.end(), ram.begin()+0x1f000);
        std::copy(body.begin(), body.end(), ram.begin());
        position = std::uint64_t(boot_record.end_sample) * clock;
        signal = false;
        return true;
    }

    bool playing_mzt() const { return mzt && playing(); }
    std::uint64_t position_ms() const { return rate ? position / clock * 1000 / rate : 0; }
    std::uint64_t duration_ms() const { return rate ? std::uint64_t(samples.size()) * 1000 / rate : 0; }
    const char* transport_label() const
    {
        if (!inserted()) return "No tape";
        if (manual_target || searching) return transport == Transport::Rewind ? "APSS backward" : "APSS forward";
        switch (transport) {
        case Transport::Play: return "Playing";
        case Transport::Rewind: return "Rewinding";
        case Transport::FastForward: return "Fast forward";
        case Transport::Stop: return "Stopped";
        }
        return "Stopped";
    }

    std::array<int, 2> monitor_samples(std::uint64_t tick, bool stereo, bool data_only) const
    {
        if (transport != Transport::Play || tick < tick_before) return {};
        const auto sample_index = (position + (tick - tick_before) * rate) / clock;
        if (sample_index >= samples.size()) return {};
        const int left = samples[sample_index];
        if (data_only || voice.empty()) return {left, left};
        const int right = voice[sample_index];
        return {stereo ? left : right, right};
    }

    void eject()
    {
        samples.clear();
        mzt = false;
        voice.clear();
        markers.clear();
        transport = Transport::Stop;
        position = 0;
        signal = false;
        apss_until = 0;
        searching = false;
        manual_target.reset();
    }

    void reset_clock()
    {
        tick_before = 0;
        control = 0xff;
        transport = Transport::Stop;
        signal = false;
        apss_until = 0;
        searching = false;
        manual_target.reset();
    }

    void set_transport(Transport next, std::uint64_t tick)
    {
        advance(tick);
        if (inserted()) transport = next;
        searching = false;
        manual_target.reset();
        apss_until = 0;
        if (next != Transport::Play) signal = false;
    }

    bool seek_marker(bool forward, std::uint64_t tick)
    {
        advance(tick);
        const auto marker = forward ? std::upper_bound(markers.begin(), markers.end(), position) :
            std::lower_bound(markers.begin(), markers.end(), position);
        if (forward ? marker == markers.end() : marker == markers.begin()) return false;
        const auto target = forward ? *marker : *std::prev(marker);
        set_transport(forward ? Transport::FastForward : Transport::Rewind, tick);
        manual_target = target;
        return true;
    }

    void write_control(unsigned value, std::uint64_t tick)
    {
        advance(tick);
        const auto previous = control;
        const auto falling = previous & ~value;
        control = value;
        if (falling & 8) set_transport(Transport::Stop, tick);
        else if (falling & 4) set_transport(Transport::Play, tick);
        else if (falling & 3) {
            const auto requested = falling & 2 ? Transport::FastForward : Transport::Rewind;
            // APSS-P can be released in the same write that pulses the drive command.
            if (transport != requested || (!manual_target && !searching)) {
                set_transport(requested, tick);
                searching = inserted() && !(previous & value & 0x80);
            }
        } else if ((falling & 0x80) && !manual_target &&
            (transport == Transport::FastForward || transport == Transport::Rewind)) {
            searching = true;
        }
    }

    void advance(std::uint64_t tick)
    {
        const auto elapsed = tick - tick_before;
        tick_before = tick;
        if (!moving()) return;
        const auto end = std::uint64_t(samples.size()) * clock;
        const auto delta = elapsed * rate * (transport == Transport::Play ? 1 : 8);
        if (manual_target) {
            const auto target = *manual_target;
            const auto distance = position < target ? target - position : position - target;
            if (delta >= distance) {
                position = target;
                transport = Transport::Stop;
                manual_target.reset();
                return;
            }
        }
        if (searching) {
            if (transport == Transport::Rewind) {
                const auto marker = std::lower_bound(markers.begin(), markers.end(), position);
                if (marker != markers.begin() && position - *std::prev(marker) <= delta) apss_until = tick + clock * 35 / 100;
            } else if (transport == Transport::FastForward) {
                const auto marker = std::upper_bound(markers.begin(), markers.end(), position);
                if (marker != markers.end() && *marker - position <= delta) apss_until = tick + clock * 35 / 100;
            }
        }
        if (transport == Transport::Rewind) {
            if (delta < position) {
                position -= delta;
                return;
            }
            position = 0;
            transport = control & 0x40 ? Transport::Stop : Transport::Play;
            searching = false;
        } else if (delta >= end - position) {
            position = end;
            transport = transport == Transport::Play && !(control & 0x20) ? Transport::Rewind : Transport::Stop;
            searching = false;
            signal = false;
        } else {
            position += delta;
        }
    }

    unsigned status(std::uint64_t tick)
    {
        advance(tick);
        if (transport == Transport::Play && position / clock < samples.size()) {
            const auto sample = samples[position / clock];
            if (sample > 512) signal = true;
            if (sample < -512) signal = false;
        }
        const bool read_bit = searching || tick < apss_until ? tick < apss_until :
            transport != Transport::Play || signal;
        return 0x10 | (inserted() ? 0 : 0x20) | (moving() ? 0 : 0x08) | (read_bit ? 0x40 : 0);
    }

    template<class Archive> void snapshot(Archive& a)
    {
        bool has_target = manual_target.has_value();
        auto target = manual_target.value_or(0);
        unsigned mode = static_cast<unsigned>(transport);
        a(control, position, tick_before, apss_until, has_target, target, mode, signal, searching);
        a.require(mode <= static_cast<unsigned>(Transport::FastForward));
        a.require(position <= std::uint64_t(samples.size()) * clock);
        if (a.reading()) {
            transport = static_cast<Transport>(mode);
            manual_target = has_target ? std::optional<std::uint64_t>(target) : std::nullopt;
        }
    }

private:
    void find_markers()
    {
        markers.clear();
        if (voice.empty()) return;
        // A marker is a sustained tone near the 2.85 kHz measured on the left track.
        const unsigned window = std::max(1u, rate / 50);
        std::size_t previous_edge = 0, start = 0;
        unsigned tone_windows = 0, quiet_windows = 0;
        int polarity = 0;
        bool latched = false;
        for (std::size_t offset = 0; offset + window <= samples.size(); offset += window) {
            unsigned edges = 0, tone_edges = 0;
            for (std::size_t i = offset; i < offset + window; ++i) {
                const int next = samples[i] > 512 ? 1 : samples[i] < -512 ? -1 : 0;
                if (!next || next == polarity) continue;
                const auto interval = (i - previous_edge) * 2;
                ++edges;
                if (interval * 1900 <= rate && interval * 4500 >= rate) ++tone_edges;
                polarity = next;
                previous_edge = i;
            }
            if (edges >= 88 && edges <= 144 && tone_edges * 4 >= edges * 3) {
                quiet_windows = 0;
                if (tone_windows++ == 0) start = offset;
                if (!latched && tone_windows >= 3) {
                    markers.push_back(std::uint64_t(start) * clock);
                    latched = true;
                }
            } else {
                tone_windows = 0;
                if (++quiet_windows >= 3) latched = false;
            }
        }
    }

    const unsigned clock;
    std::vector<std::int16_t> samples, voice;
    std::vector<std::uint64_t> markers;
    unsigned rate = 0, control = 0xff;
    std::uint64_t position = 0, tick_before = 0;
    std::uint64_t apss_until = 0;
    std::optional<std::uint64_t> manual_target;
    Transport transport = Transport::Stop;
    bool signal = false;
    bool searching = false;
    mzt_tape::BootRecord boot_record;
    bool mzt = false;
};
