#include <charconv>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <filesystem>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "devices/boot_audio.h"
#include "core/ipl_revision.h"
#include "core/font_revision.h"
#include "core/compat_boot_keys.h"
#ifdef MZ2500_SDL
#include "devices/serial_sio.h"
struct LocalSerialTransport {bool connected()const{return false;}unsigned generation()const{return 0;}int receive(){return -1;}void send(unsigned){}bool writable()const{return true;}unsigned signals()const{return 0;}void clear_receive(){}bool configure(unsigned,unsigned,unsigned,unsigned,bool,bool,bool){return false;}};
#endif
#include "devices/boot_interrupts.h"
#include "devices/boot_pit.h"
#include "devices/boot_sasi.h"
#include "devices/floppy_image_file.h"
#include "devices/joystick_port.h"
#ifdef MZ2500_SDL
#include "devices/boot_emm.h"
#include "devices/boot_rtc.h"
#include "sdl/sdl_terminal.h"
#ifdef _WIN32
#include <shellapi.h>
#endif
#include "sdl/sdl_cassette.h"
#include "core/state_archive.h"
#include "core/state_slots.h"
#ifdef __EMSCRIPTEN__
#include "web/web_serial.h"
extern "C" EMSCRIPTEN_KEEPALIVE const char* mz2500_core_version()
{
    return MZ2500_CORE_VERSION;
}

EM_JS(int, web_emm_sync, (uint8_t* data, unsigned size, int phase), {
    return Module.syncEmm(HEAPU8.subarray(data, data + size), phase);
});
EM_JS(int, web_state_next, (), { return Module.stateNext(); });
EM_JS(void, web_state_complete, (const char* status, const char* warning), {
    Module.stateComplete(UTF8ToString(status), warning ? UTF8ToString(warning) : "");
});
EM_JS(int, web_fd_action, (int slot), { return Module.fdAction(slot); });
EM_JS(int, web_fd_protection, (int slot, int fallback), { return Module.fdProtection(slot, fallback); });
EM_JS(int, web_fd_set_protection, (int slot, int value), { return Module.fdSetProtection(slot, value); });
EM_JS(int, web_media_next, (char* path, int size), {
    return Module['mediaNext'](path, size);
});
EM_JS(void, web_media_complete, (int ok, const char* status), {
    Module['mediaComplete'](ok, status);
});
EM_JS(void, web_joystick_state, (unsigned buttons), {
    if (Module['joystickState']) Module['joystickState'](buttons);
});
EM_JS(unsigned, web_joystick_input, (), {
    return Module['joystickInput'] ? Module['joystickInput']() : 0;
});
EM_JS(void, web_joystick_reads, (unsigned status), {
    if (Module['joystickReads']) Module['joystickReads'](status);
});
EM_JS(int, web_joystick_trace_enabled, (), {
    return Module['joystickTrace'] ? 1 : 0;
});
EM_JS(void, web_joystick_trace, (const char* line), {
    Module['joystickTrace'](Module.UTF8ToString(line));
});
EM_JS(int, web_ime_input, (int available, uint8_t* data, unsigned capacity), {
    if (!Module['slashIme']) return 0;
    return Module['slashIme'](available, HEAPU8, data, capacity);
});
EM_JS(int, web_keyboard_input, (), {
    return Module['keyboardInput'] ? Module['keyboardInput']() : 0;
});
EM_JS(unsigned, web_audio_levels, (int compatibility), {
    return Module['audioLevels'] ? Module['audioLevels'](compatibility) : (100 | (100 << 8));
});
EM_JS(void, web_set_tape_audio, (unsigned mode, int compatibility_data), {
    Module.setTapeAudio(mode, compatibility_data);
});
EM_JS(int, web_debug_command, (), { return Module.takeDebugCommand(); });
EM_JS(int, web_debug_terminal_next, (char* buffer, int size), {
    const command = Module.takeDebuggerLine();
    if (!command) return 0;
    stringToUTF8(command, buffer, size);
    return 1;
});
EM_JS(void, web_debug_terminal_output, (const char* report), {
    Module.debuggerOutput(UTF8ToString(report));
});
EM_JS(int, web_debug_video_request, (unsigned panel), { return Module.debugVideoRequest(panel); });
EM_JS(void, web_debug_video_pages, (unsigned panel, unsigned count), { Module.debugVideoPages(panel, count); });
EM_JS(int, web_debug_registers_visible, (), { return Module.debugRegistersVisible(); });
EM_JS(void, web_debug_registers, (const char* text), { Module.debugRegisters(UTF8ToString(text)); });
EM_JS(void, web_debug_video, (unsigned panel, int mode, const std::uint8_t* data, unsigned size,
    const std::uint8_t* palette, unsigned palette_size), {
    Module.debugVideo(panel, mode, HEAPU8.subarray(data, data + size),
        palette_size ? HEAPU8.subarray(palette, palette + palette_size) : null);
});
EM_JS(void, web_debug_paused, (int paused, unsigned pc), { Module.debugPaused(paused, pc); });
EM_JS(void, web_show_machine_mode, (int mode, int crt), { Module.showMachineMode(mode, crt); });
EM_JS(void, web_read_media_name, (unsigned slot, char* output, unsigned capacity), {
    Module.stringToUTF8(Module.mountedMediaName(slot), output, capacity);
});
EM_JS(void, web_media_ejected, (unsigned slot), { Module.mediaEjected(slot); });
EM_JS(int, web_boot_mode, (), { return Module.bootMode(); });
EM_JS(unsigned, web_initial_clock, (), { return Module.initialCpuClock(); });
EM_JS(unsigned, web_initial_speed, (), { return Module.initialExecutionSpeed(); });
EM_JS(unsigned, web_timing_request, (), { return Module.takeTimingRequest(); });
EM_JS(int, web_hdd_writable, (unsigned unit), { return Module.hddWritable(unit); });
EM_JS(int, web_media_writable, (unsigned slot), { return Module.mediaWritable(slot) ? 1 : 0; });
EM_JS(int, web_media_dirty, (unsigned slot), { return Module.markMediaDirty(slot) ? 1 : 0; });
EM_ASYNC_JS(int, web_media_remove, (unsigned slot), { return await Module.flushMedia(slot, true); });
EM_ASYNC_JS(int, web_media_flush, (unsigned slot), { return await Module.flushMedia(slot); });
EM_JS(void, web_set_boot_mode, (int mode), { Module.setBootMode(mode); });
EM_JS(int, web_crt_mode, (), { return Module.crtMode(); });
EM_JS(void, web_set_crt_mode, (int mode), { Module.setCrtMode(mode); });
EM_JS(int, web_compat_boot_target, (), { return Module.compatBootTarget(); });
EM_JS(void, web_set_compat_boot_target, (int mode), { Module.setCompatBootTarget(mode); });
EM_JS(int, web_compat_boot_request, (), { return Module.takeCompatBootRequest(); });
EM_JS(void, web_compat_boot_result, (const char* message), { Module.compatBootResult(UTF8ToString(message)); });
EM_JS(int, web_monitor_mode, (), { return Module.monitorMode(); });
EM_JS(void, web_set_monitor_mode, (int mode), { Module.setMonitorMode(mode); });
EM_JS(int, web_emm_expansion, (), { return Module.emmExpansion(); });
EM_JS(void, web_set_emm_expansion, (int enabled), { Module.setEmmExpansion(enabled); });
EM_JS(void, web_machine_stopped, (), {
    setTimeout(() => Module['machineStopped']?.(), 0);
});
#endif
#endif
#ifdef MZ2500_SDL_PICO
#ifdef __EMSCRIPTEN__
#include "web/web_pico.h"
#else
#include "sdl/sdl_pico.h"
#endif
#endif

#define CHIPS_IMPL
#include "vendor/chips/z80.h"
#ifdef MZ2500_SDL
#include "debugger/sdl_debugger.h"
#endif

static std::vector<std::uint8_t> load(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

#include "devices/boot_floppy.h"

static void print_map(const std::array<unsigned, 8>& map)
{
    std::fputs("MMU", stdout);
    for (const auto page : map) std::printf(" %02X", page);
    std::putchar('\n');
}

static bool has_slash_prompt(const std::array<std::uint8_t, 0x1800>& text, unsigned origin)
{
    const auto matches = [&](unsigned cell, std::string_view prompt) {
        for (const char expected : prompt) {
            const auto code = (text[cell] >> 2) | ((text[0x1000 + cell] & 3) << 6);
            if (code != expected) return false;
            cell = (cell + 1) & 0x7ff;
        }
        return true;
    };
    for (unsigned row = 0; row < 25; ++row) {
        const auto cell = (origin + row * 80) & 0x7ff;
        if (matches(cell, "slash>")) return true;
        if (matches(cell, "FD") || matches(cell, "HD")) {
            for (const auto drive : {"1:>", "2:>", "3:>", "4:>"}) {
                if (matches((cell + 2) & 0x7ff, drive)) return true;
            }
        }
    }
    return false;
}

#ifdef MZ2500_SDL
#include "sdl/sdl_preferences.h"
struct SdlLaunch {
    std::array<std::filesystem::path, 4> floppy;
    std::array<std::filesystem::path, 2> hdd;
    std::string host;
#ifdef _WIN32
    std::string serial_port, serial_peer;
    bool start_serial_listening = false;
#endif
    std::array<bool, 2> hdd_readonly{true, true};
    std::array<bool, 4> fdd_readonly{true,true,true,true};
    bool host_enabled = true, midi_enabled = false, joystick_enabled = true;
    unsigned clock = 6000000, speed = 100;
    unsigned boot_mode = 0;
    std::filesystem::path state_directory;
    bool emm_expansion = false;
    bool initialize_emm = false;
    bool crt_15khz = false, virtual16 = false;
    unsigned compat_boot_target = 0;
    int compat_boot_once = -1;
    BootEmm session_emm{0};
    std::array<bool, 2> rom_settings_pending{};
    std::array<std::string, 2> joystick_devices{"auto", "auto"};
};
static constexpr int sdl_restart = 42;

#ifdef _WIN32
static bool standalone_windows_launch = false;
#endif

static int sdl_startup_error(const std::string& message, int code = 2)
{
    std::fprintf(stderr, "%s\n", message.c_str());
#ifdef _WIN32
    if (standalone_windows_launch)
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "MZ-2500 SDL", message.c_str(), nullptr);
#endif
    return code;
}

static std::string menu_path(const char* path)
{
    std::string filename = path ? path : "";
    if (filename.size() > 1 && filename.front() == '"' && filename.back() == '"')
        filename = filename.substr(1, filename.size() - 2);
#ifndef _WIN32
    if (filename.size() > 2 && filename[1] == ':' && (filename[2] == '\\' || filename[2] == '/')) {
        const char drive = filename[0] >= 'A' && filename[0] <= 'Z' ? char(filename[0] - 'A' + 'a') : filename[0];
        filename = std::string("/mnt/") + drive + filename.substr(2);
        std::replace(filename.begin(), filename.end(), '\\', '/');
    }
#endif
    return filename;
}

static int run_emulator(int argc, char** argv, SdlLaunch& launch, SdlPreferences& preferences,
    SdlCassette& cassette, SdlTerminal& terminal, const std::vector<std::uint8_t>& font,
    const std::vector<std::uint8_t>& dictionary)
#else
int main(int argc, char** argv)
#endif
{
    for (int i=1;i<argc;++i) if (std::string_view(argv[i]) == "--hdd-write") {
        std::fputs("--hdd-write was removed. Use --hdd and the HD menu Write protect setting.\n", stderr);
        return 2;
    }

    std::uint64_t tick = 0;
#ifdef MZ2500_SDL
    cassette.reset_clock();
#ifdef __EMSCRIPTEN__
    WebSerial web_serial;
#endif
#ifdef _WIN32
    auto serial = std::make_unique<WindowsSerial>();
    terminal.serial_port.clear();
    terminal.serial_listening = false;
    DWORD serial_error = ERROR_SUCCESS;
    const auto connect_serial = [&](const std::string& port, const std::string& peer = {}) {
        auto next = std::make_unique<WindowsSerial>();
        if (!next->open(port)) {
            serial_error = GetLastError();
            return false;
        }
        if (!peer.empty()) {
            for (unsigned retry = 0; retry < 40 && !com0com_listener::visible(peer); ++retry)
                SDL_Delay(50);
            if (!com0com_listener::visible(peer)) {
                serial_error = ERROR_FILE_NOT_FOUND;
                return false;
            }
        }
        next->inherit_configuration(*serial);
        serial = std::move(next);
        launch.serial_port = port;
        launch.serial_peer = peer;
        terminal.serial_listening = !peer.empty();
        terminal.serial_port = peer.empty() ? port : peer;
        if (peer.empty()) std::fprintf(stderr, "RS-232C connected: %s\n", port.c_str());
        else std::fprintf(stderr, "RS-232C listening: %s\n", peer.c_str());
        return true;
    };
    const auto start_serial_listener = [&]() -> const char* {
        using namespace com0com_listener;
        if (const auto peer = registered_peer(); !peer.empty())
            return connect_serial(endpoint, peer) ? nullptr :
                "Cannot start the COM listener. Check whether the pair is in use.";
        const auto setup = setup_path();
        if (setup.empty()) return "com0com driver and setup tool are required.";
        auto listing = list(setup);
        if (listing.canceled) return "COM listener setup canceled.";
        if (!listing.success) return "Cannot inspect com0com ports.";
        std::istringstream existing(listing.output);
        auto peer = peer_port(existing);
        if (peer.empty()) {
            if (listing.output.find("PortName=MZ2500EMU") != std::string::npos)
                return "The existing emulator pair has incompatible port settings.";
            const auto result = run_setup(setup,
                L"--wait 15 install PortName=MZ2500EMU,ExclusiveMode=yes,EmuBR=yes "
                L"PortName=COM#,PlugInMode=yes,EmuOverrun=yes", true);
            if (result.canceled) return "COM listener setup canceled.";
            if (!result.success) return "Cannot create a com0com port pair.";
            listing = list(setup);
            if (listing.canceled) return "COM listener setup canceled.";
            if (!listing.success) return "Pair created, but cannot read its COM number.";
            std::istringstream created(listing.output);
            peer = peer_port(created);
            if (peer.empty()) return "Pair created, but no external COM port was assigned.";
        }
        return connect_serial(endpoint, peer) ? nullptr :
            "Cannot start the COM listener. Check whether the pair is in use.";
    };
    if (launch.start_serial_listening) {
        launch.start_serial_listening = false;
        if (const auto* error = start_serial_listener()) return sdl_startup_error(error, 1);
    }
    if (!serial->connected() && !launch.serial_port.empty() && !connect_serial(launch.serial_port, launch.serial_peer)) {
        return sdl_startup_error("Cannot open serial port " + launch.serial_port +
            " (Windows error " + std::to_string(serial_error) + ").", 1);
    }
#endif
    const bool video_expansion = argc < 2 || std::string_view(argv[argc - 1]) != "--no-mz1r27";
    if (!video_expansion) --argc;
    if (argc != 4 && !(argc == 7 && std::string_view(argv[4]) == "--hdd")) {
        std::fputs("usage: mz2500_sdl IPL.ROM boot.D88 KANJI.ROM [--hdd image.HDD SASI.ROM] [--no-mz1r27] [--boot-mode mz2500|mz2000|mz80b]\n", stderr);
        return 2;
    }
    constexpr bool continue_boot = true;
    auto& emm = launch.session_emm;
    if (launch.initialize_emm) {
        emm.initialize(launch.emm_expansion ? 1024 : 640);
        launch.initialize_emm = false;
    } else emm.ipl_reset(launch.emm_expansion ? 1024 : 640);
    bool shared_emm = false;
#ifdef __EMSCRIPTEN__
    if (!launch.boot_mode)
        shared_emm = web_emm_sync(emm.standard_data(), BootEmm::standard_bytes, 1) != 0;
#endif
    unsigned emm_activity_frames = 0;
    terminal.emm_expansion = launch.emm_expansion;
    terminal.reset_machine_output();
    const bool default_green = launch.boot_mode != 1;
#ifdef __EMSCRIPTEN__
    const auto monitor_mode = web_monitor_mode();
    terminal.green_monitor = monitor_mode < 0 ? default_green : monitor_mode == 1;
    terminal.white_monitor = monitor_mode == 2;
#else
    const auto monitor_mode = preferences.get("monitor_mode", preferences.get("green_monitor", default_green ? "1" : "0"));
    terminal.green_monitor = monitor_mode == "1";
    terminal.white_monitor = monitor_mode == "2";
#endif
    const bool virtual16 = launch.boot_mode != 0 && launch.virtual16;
    terminal.virtual16 = virtual16;
    terminal.requested_virtual16 = launch.virtual16;
    terminal.boot_mode = launch.boot_mode;
    terminal.set_applied_boot_mode(launch.boot_mode);
#ifdef __EMSCRIPTEN__
    web_show_machine_mode(launch.boot_mode, virtual16 ? 2 : launch.crt_15khz);
#endif
    terminal.set_joystick_enabled(launch.joystick_enabled);
#ifdef MZ2500_SDL_PICO
    SdlPico pico(launch.host, launch.host_enabled, launch.midi_enabled);
    bool pico_used = false;
    std::uint64_t pico_base_us = 0, pico_base_tick = 0, pico_last_us = 0;
    terminal.host_enabled = launch.host_enabled;
    terminal.midi_enabled = launch.midi_enabled;
    terminal.set_timing(launch.boot_mode ? 4000000 : launch.clock, launch.speed, pico.has_midi());
#else
    terminal.set_timing(launch.boot_mode ? 4000000 : launch.clock, launch.speed, false);
#endif
#ifndef __EMSCRIPTEN__
    for (unsigned i = 1; i <= 4; ++i)
        if (preferences.get("frame_skip") == std::to_string(i)) terminal.set_frame_skip(i);
#endif
    unsigned break_reads = 0;
    BootSasi sasi;
#ifdef __EMSCRIPTEN__
    sasi.set_write_through([](unsigned unit, std::uint64_t, const auto&) {
        return web_media_dirty(unit + 5) != 0;
    });
#endif
    std::array<std::uint64_t, 2> hdd_activity_until{};
    bool reset_requested = false;
#ifdef __EMSCRIPTEN__
    unsigned previous_web_joystick = ~0u;
    unsigned virtual_joystick = 0;
    unsigned joystick_reads = 0;
    unsigned previous_joystick_reads = ~0u;
    const bool trace_joystick = web_joystick_trace_enabled();
#else
    const bool trace_joystick = std::getenv("MZ2500_TRACE_JOY") != nullptr;
#endif
    std::array<unsigned, 2> previous_joystick_sample{~0u, ~0u};
#ifdef MZ2500_SDL
    const auto joystick_buttons = [&](unsigned port) {
        auto buttons = terminal.joystick_buttons(port);
#ifdef __EMSCRIPTEN__
        if (terminal.joystick_enabled()) buttons |= (virtual_joystick >> (port * 6)) & 0x3f;
#endif
        return buttons;
    };
#endif
    bool ram_reset_requested = false;
    bool settings_save_failed = false;
    const bool trace_cmt = std::getenv("MZ2500_TRACE_CMT") != nullptr;
    unsigned previous_cmt_status = 0xff;
    unsigned previous_cmt_control = 0xff;
    std::string_view previous_tape_state;
    const auto log_cmt = [&](const char* event, unsigned value) {
        std::fprintf(stderr, "CMT %s=%02X emu=%.3f s host=%u ms tape=%llu ms state=%s audio_queue=%u ms\n",
            event, value, double(tick) / BootAudio::cpu_hz, SDL_GetTicks(),
            static_cast<unsigned long long>(cassette.position_ms()), cassette.transport_label(),
            terminal.queued_audio_ms());
    };
    std::vector<std::uint8_t> sasi_rom;
    std::filesystem::path sasi_path;
    if (argc == 7) {
        sasi_path = std::filesystem::u8path(argv[6]);
    } else {
        auto default_sasi = std::filesystem::u8path(argv[1]).parent_path() / "SASI.ROM";
#ifndef __EMSCRIPTEN__
        // ROM selection may point outside roms; preserve the usual optional SASI ROM.
        if (!std::filesystem::is_regular_file(default_sasi)) default_sasi = launch.state_directory / "roms/SASI.ROM";
#endif
        if (std::filesystem::is_regular_file(default_sasi)) sasi_path = default_sasi;
    }
#ifndef __EMSCRIPTEN__
    terminal.hdd_paths = {};
#endif
    if (!sasi_path.empty()) {
        sasi_rom = load(sasi_path);
        if (sasi_rom.size() != 32768) {
            return sdl_startup_error("Expected a 32 KiB SASI ROM.\n" + sasi_path.u8string());
        }
        for (unsigned unit = 0; unit < launch.hdd.size(); ++unit) {
            if (!launch.hdd[unit].empty() &&
                !sasi.open(launch.hdd[unit], !launch.hdd_readonly[unit], unit)) {
                return sdl_startup_error("Cannot open the 256-byte-sector HDD image.\n" + launch.hdd[unit].u8string());
            }
#ifndef __EMSCRIPTEN__
            if (!launch.hdd[unit].empty())
                terminal.hdd_paths[unit] = std::filesystem::absolute(launch.hdd[unit]);
#endif
        }
    }
    unsigned sasi_rom_page = 0;
#else
    const bool continue_boot = (argc == 5 || argc == 6) && std::string_view(argv[4]) == "--continue";
    const bool capture_audio = argc == 6 && continue_boot;
    if (argc != 3 && argc != 4 && !continue_boot) {
        std::fputs("usage: ipl_probe IPL.ROM boot.D88 [TVRAM.bin [--continue [audio.wav]]]\n", stderr);
        return 2;
    }
#endif
    const auto rom_path = std::filesystem::u8path(argv[1]);
#ifdef MZ2500_SDL
    terminal.set_ipl_revision({});
#endif
    const auto rom = load(rom_path);
#ifdef MZ2500_SDL
    const unsigned mzt_gate = launch.boot_mode && rom.size() == 32768 &&
        !std::memcmp(rom.data()+0x7fe0, "IPL_COMPAT", 10) &&
        !std::memcmp(rom.data()+0x7fd8, "MZTF01", 6)
        ? rom[0x7fde]+256u*rom[0x7fdf] : 0;
#endif
    if (rom.size() != 32768) {
#ifdef MZ2500_SDL
        return sdl_startup_error("Expected a 32 KiB IPL ROM.\n" + rom_path.u8string());
#else
        std::fputs("expected a 32 KiB IPL ROM\n", stderr);
        return 2;
#endif
    }
#ifdef MZ2500_SDL
    terminal.set_ipl_revision(ipl_revision(rom.data(), rom.size()));
    terminal.set_font_revision(font_revision(font.data(), font.size()));
    terminal.compat_boot_available = launch.boot_mode == 0 && has_compat_boot_keys(rom.data(), rom.size());
    terminal.compat_boot_target = launch.compat_boot_target;
    terminal.compat_boot_restart_pending = false;
    CompatBootKeys boot_keys(terminal.compat_boot_available, launch.compat_boot_target, launch.compat_boot_once);
    launch.compat_boot_once = -1;
#ifdef __EMSCRIPTEN__
    EM_ASM({Module.compatBootAvailable(!!$0);}, int(terminal.compat_boot_available));
#endif
    std::array<std::vector<std::uint8_t>, 4> images;
#ifdef __EMSCRIPTEN__
    const auto update_web_floppy_name = [&](unsigned drive) {
        std::array<char, 1024> name{};
        web_read_media_name(drive + 1, name.data(), name.size());
        terminal.floppy_names[drive] = name.data();
    };
#endif
    for (unsigned drive = 0; drive < images.size(); ++drive) {
#ifdef __EMSCRIPTEN__
        update_web_floppy_name(drive);
#else
        terminal.set_floppy_path(drive, launch.floppy[drive]);
#endif
        if (launch.floppy[drive].empty()) continue;
        images[drive] = load(launch.floppy[drive]);
        if (images[drive].size() < 0x2b0) {
            std::fputs("Expected a D88 image.\n", stderr);
            return 2;
        }
    }
    // The MZ-2000/80B compatibility path retains its idle Force Interrupt response.
    const bool idle_force_type1 = launch.boot_mode == 0;
    std::array<BootFloppy, 4> drives{BootFloppy(images[0], idle_force_type1),
        BootFloppy(images[1], idle_force_type1), BootFloppy(images[2], idle_force_type1),
        BootFloppy(images[3], idle_force_type1)};
    for(unsigned unit=0;unit<drives.size();++unit) {
        drives[unit].set_writer([&,unit](const auto& replacement) {
#ifdef __EMSCRIPTEN__
            if (!web_media_writable(unit + 1)) return false;
#endif
            if (!save_floppy_image(launch.floppy[unit],images[unit],replacement)) return false;
            images[unit]=replacement;
#ifdef __EMSCRIPTEN__
            return web_media_dirty(unit + 1) != 0;
#else
            return true;
#endif
        });
        drives[unit].media_changed();
        bool host_writable=true;
#ifdef __EMSCRIPTEN__
        host_writable=web_media_writable(unit+1)!=0;
#endif
        bool requested = launch.fdd_readonly[unit];
#ifdef __EMSCRIPTEN__
        requested = web_fd_protection(unit+1, requested);
#endif
        const bool protect=floppy_mount_readonly(launch.floppy[unit],images[unit],requested,host_writable);
        drives[unit].set_write_protected(protect);
        terminal.fdd_write_protected[unit]=protect;
    }
    unsigned fd_drive = 0;
    const auto mount_floppy = [&](unsigned drive, const char* path) {
        // Validate a replacement before aborting any read on the old disk.
        if (drive >= drives.size() || drives[drive].writing_sector()) return false;
        std::vector<std::uint8_t> replacement;
        if (path) {
            replacement = load(std::filesystem::u8path(menu_path(path)));
            if (replacement.size() < 0x2b0) return false;
            const auto* header = replacement.data() + 0x1c;
            const auto size = unsigned(header[0]) | (unsigned(header[1]) << 8) |
                (unsigned(header[2]) << 16) | (unsigned(header[3]) << 24);
            if (size < 0x2b0 || size > replacement.size()) return false;
        }
        const auto new_path=std::filesystem::u8path(menu_path(path));
        bool host_writable=true;
#ifdef __EMSCRIPTEN__
        host_writable=web_media_writable(drive+1)!=0;
#endif
        bool requested = launch.fdd_readonly[drive];
#ifdef __EMSCRIPTEN__
        requested = web_fd_protection(drive+1, requested);
#endif
        const bool protect=floppy_mount_readonly(new_path,replacement,requested,host_writable);
#ifdef __EMSCRIPTEN__
        if (!web_media_remove(drive + 1)) return false;
#endif
        launch.floppy[drive] = new_path;
#ifdef __EMSCRIPTEN__
        terminal.floppy_names[drive] = new_path.filename().u8string();
#else
        terminal.set_floppy_path(drive, new_path);
#endif
        images[drive].swap(replacement);
        drives[drive].media_changed();
        drives[drive].set_write_protected(protect);
        terminal.fdd_write_protected[drive]=protect;
#ifdef __EMSCRIPTEN__
        if (!path) web_media_ejected(drive + 1);
#endif
        return true;
    };
    const auto update_tape_status = [&] {
        const bool fast_load = terminal.set_tape_fast_load(cassette.playing_mzt());
        terminal.set_cmt_status(cassette.moving(), fast_load ? "Fast load" : cassette.transport_label(),
            cassette.position_ms(), cassette.duration_ms());
    };
#ifdef __EMSCRIPTEN__
    const StateSlots state_slots("/");
#else
    const StateSlots state_slots(launch.state_directory);
    for (unsigned slot = 0; slot < StateSlots::count; ++slot) terminal.state_labels[slot] = state_slots.label(slot);
#endif
    std::function<const char*(bool, unsigned, bool)> state_action;
#ifndef __EMSCRIPTEN__
    std::function<bool()> open_debugger;
#endif
    const auto apply_setting = [&](SdlSetting action, unsigned drive, const char* value) -> const char* {
#ifdef _WIN32
        if (action == SdlSetting::DisconnectSerial) {
            serial->close();
            launch.serial_port.clear();
            launch.serial_peer.clear();
            terminal.serial_port.clear();
            terminal.serial_listening = false;
            return "RS-232C disconnected.";
        }
        if (action == SdlSetting::ListenSerial) {
            if (terminal.serial_listening) return "COM listener is already open.";
            const auto* error = start_serial_listener();
            return error ? error : "Open the displayed COM port in your terminal app.";
        }
        if (action == SdlSetting::ConnectSerial) {
            if (terminal.serial_port == value) return "COM port is already open.";
            return connect_serial(value) ? "COM port opened." : "Cannot open COM port. Check whether it is in use.";
        }
#endif
#ifndef __EMSCRIPTEN__
        if (action == SdlSetting::SelectIplRom || action == SdlSetting::SelectKanjiRom ||
            action == SdlSetting::ToggleIplRom || action == SdlSetting::ToggleKanjiRom) {
            const bool ipl = action == SdlSetting::SelectIplRom || action == SdlSetting::ToggleIplRom;
            const unsigned index = ipl ? 0 : 1;
            const std::string key = ipl ? "ipl_rom" : "kanji_rom";
            const auto enabled_key = key + "_enabled";
            const bool selecting = action == SdlSetting::SelectIplRom || action == SdlSetting::SelectKanjiRom;
            const bool enabled = selecting || !terminal.rom_override_enabled[index];
            const auto selected = selecting ? std::string(value) : preferences.get(key);
            const auto path = enabled ? std::filesystem::u8path(selected)
                : launch.state_directory / "roms" / (ipl ? "IPL.ROM" : "KANJI.ROM");
            if (load(path).size() != (ipl ? 32768u : 262144u))
                return ipl ? "Select a readable 32 KiB IPL ROM." : "Select a readable 256 KiB KANJI ROM.";
            const auto old = preferences.get(key), old_enabled = preferences.get(enabled_key);
            if (selecting) preferences.set(key, selected);
            preferences.set(enabled_key, enabled ? "1" : "0");
            if (!preferences.save()) {
                if (old.empty()) preferences.erase(key); else preferences.set(key, old);
                if (old_enabled.empty()) preferences.erase(enabled_key); else preferences.set(enabled_key, old_enabled);
                return "Cannot save ROM settings.";
            }
            terminal.rom_override_enabled[index] = enabled;
            terminal.rom_override_paths[index] = selected;
            launch.rom_settings_pending[index] = true;
            return "ROM setting saved. Use IPL Reset to apply.";
        }
        if (action == SdlSetting::New2D || action == SdlSetting::New2DD) {
            if (drive >= drives.size() || drives[drive].writing_sector()) return "FD is writing. Create canceled.";
            auto path = std::filesystem::u8path(menu_path(value));
            if (path.empty() || path.filename().empty()) return "Enter a D88 file name.";
            if (!path.has_extension()) path += ".d88";
            std::error_code error;
            if (std::filesystem::exists(path, error)) return "File already exists. Choose a new name.";
            if (error || !create_floppy_image(path, blank_floppy_image(action == SdlSetting::New2DD)))
                return "Cannot create D88. Check the path and write access.";
            return mount_floppy(drive, path.u8string().c_str())
                ? "New D88 created and mounted." : "D88 created, but could not be mounted.";
        }
        if (action == SdlSetting::Debugger) return open_debugger() ? "Debugger opened." : "Cannot open debugger.";
        if (action == SdlSetting::SaveState || action == SdlSetting::LoadState)
            return state_action(action == SdlSetting::SaveState, drive, value != nullptr);
#endif
        if (action == SdlSetting::InitializeEmm) {
            if (sasi.busy() || std::any_of(drives.begin(), drives.end(),
                    [](const auto& drive) { return drive.writing_sector(); }))
                return "Disk I/O is busy. Close menu and wait before initializing EMM.";
#ifdef __EMSCRIPTEN__
            const int prepared = EM_ASM_INT({
                return Module.prepareEmmReset(HEAPU8.subarray($0, $0 + $1), $2, !!$3);
            }, emm.standard_data(), unsigned(BootEmm::standard_bytes),
                launch.emm_expansion ? 1024 : 640, int(shared_emm));
            if (prepared <= 0) return prepared < 0 ? "EMM operation is busy. Retry after it completes." : "EMM initialization canceled.";
            // prepareEmmReset has preserved the exchange disk and detached it.
            // Do not run phase 2 again: that would overwrite the preserved snapshot.
            shared_emm = false;
#else
            const SDL_MessageBoxButtonData buttons[] = {
                {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 0, "Cancel"},
                {0, 1, "Initialize and restart"}
            };
            const SDL_MessageBoxData prompt{SDL_MESSAGEBOX_WARNING, nullptr, "Initialize EMM",
                launch.emm_expansion
                    ? "Initialize ordinary EMM (1 MB) and restart IPL? All ordinary EMM data will be erased."
                    : "Initialize ordinary EMM (640 KB) and restart IPL? All ordinary EMM data will be erased.",
                2, buttons, nullptr};
            int choice = 0;
            if (SDL_ShowMessageBox(&prompt, &choice) != 0 || choice != 1)
                return "EMM initialization canceled.";
#endif
            launch.initialize_emm = true;
            reset_requested = true;
            return nullptr; // Confirmation succeeded; close the menu and restart now.
        }
        if (action == SdlSetting::ToggleEmmExpansion) {
            const bool next = !launch.emm_expansion;
            if (next != emm.expanded()) {
#ifdef __EMSCRIPTEN__
                if (!EM_ASM_INT({return Module.confirmEmmChange($0);}, int(next)))
                    return "EMM change canceled.";
#else
                const SDL_MessageBoxButtonData buttons[] = {
                    {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 0, "Cancel"},
                    {0, 1, "Change capacity"}
                };
                const SDL_MessageBoxData prompt{SDL_MESSAGEBOX_WARNING, nullptr, "EMM",
                    next ? "Switch to 1 MB? IPL Reset will erase all ordinary EMM data."
                         : "Switch to 640 KB? IPL Reset will erase all ordinary EMM data.",
                    2, buttons, nullptr};
                int choice = 0;
                if (SDL_ShowMessageBox(&prompt, &choice) != 0 || choice != 1)
                    return "EMM change canceled.";
#endif
            }
            launch.emm_expansion = terminal.emm_expansion = next;
#ifdef __EMSCRIPTEN__
            web_set_emm_expansion(launch.emm_expansion);
#else
            preferences.set("emm_expansion", launch.emm_expansion ? "1" : "0");
#endif
            return next == emm.expanded() ? "EMM capacity unchanged." : "EMM setting saved. Use IPL Reset to apply.";
        }
        if (action == SdlSetting::CompatBootDefault || action == SdlSetting::CompatBootOnce) {
            if (!terminal.compat_boot_available) return "Requires compatible IPL in MZ-2500 mode.";
            if (drive > 3) return "Invalid IPL boot target.";
            if (action == SdlSetting::CompatBootDefault) {
                terminal.compat_boot_target = launch.compat_boot_target = drive;
#ifdef __EMSCRIPTEN__
                web_set_compat_boot_target(drive);
#else
                preferences.set("compat_boot_target", std::to_string(drive));
#endif
                return "Boot target saved. Applies at IPL Reset.";
            }
            if (sasi.busy() || std::any_of(drives.begin(), drives.end(),
                [](const auto& disk) { return disk.writing_sector(); }))
                return "Media busy. IPL reset canceled.";
            launch.compat_boot_once = int(drive);
            terminal.compat_boot_restart_pending = reset_requested = true;
            return "One-time boot target selected. Restarting IPL.";
        }
        if (action == SdlSetting::CrtMode) {
            if (drive > 2 || (drive == 2 && !launch.boot_mode)) return "Invalid CRT mode.";
            const bool next16 = drive == 2 ? !launch.virtual16 : launch.virtual16 && !launch.boot_mode;
            if (next16 == launch.virtual16)
                if ((drive != 0) == launch.crt_15khz) return "CRT mode unchanged.";
            if (sasi.busy() || std::any_of(drives.begin(), drives.end(),
                [](const auto& disk) { return disk.writing_sector(); }))
                return "Media busy. CRT change canceled.";
            terminal.requested_virtual16 = launch.virtual16 = next16;
            if (drive < 2) terminal.requested_crt_15khz = launch.crt_15khz = drive != 0;
#ifdef __EMSCRIPTEN__
            web_set_crt_mode((next16 ? 2 : 0) | unsigned(launch.crt_15khz));
#else
            preferences.set("crt_16mhz", next16 ? "1" : "0");
            preferences.set("crt_15khz", launch.crt_15khz ? "1" : "0");
#endif
            reset_requested = true;
            return "CRT mode changed. Restarting IPL.";
        }
        if (action == SdlSetting::BootMode) {
            terminal.boot_mode = launch.boot_mode = drive;
#ifdef __EMSCRIPTEN__
            web_set_boot_mode(drive);
#else
            preferences.set("boot_mode", std::to_string(drive));
#endif
            return "Boot mode saved. Use IPL Reset to apply.";
        }
        if (action == SdlSetting::Reset) {
            ram_reset_requested = true;
            return "RAM reset staged. Close menu to reset.";
        }
        if (action == SdlSetting::InsertTape) {
            const auto path = std::filesystem::absolute(std::filesystem::u8path(menu_path(value)));
            if (!cassette.insert(path.u8string().c_str())) return "Cannot read this WAV or MZT tape.";
#ifdef __EMSCRIPTEN__
            preferences.set("cmt", path.u8string());
#endif
            update_tape_status();
            return "Tape inserted.";
        }
        if (action == SdlSetting::EjectTape) {
            cassette.eject();
#ifdef __EMSCRIPTEN__
            preferences.set("cmt", "");
            web_media_ejected(7);
#endif
            update_tape_status();
            return "Tape ejected.";
        }
        if (action == SdlSetting::NextTapeMarker || action == SdlSetting::PreviousTapeMarker) {
            if (!cassette.inserted()) return "No tape inserted.";
            const bool forward = action == SdlSetting::NextTapeMarker;
            if (cassette.seek_marker(forward, tick)) {
                update_tape_status();
                return forward ? "Seeking to next tape marker." : "Seeking to previous tape marker.";
            }
            return forward ? "No tape marker ahead." : "No tape marker behind.";
        }
        if (action >= SdlSetting::PlayTape && action <= SdlSetting::FastForwardTape) {
            if (!cassette.inserted()) return "No tape inserted.";
            using Transport = SdlCassette::Transport;
            constexpr std::array modes{Transport::Play, Transport::Stop, Transport::Rewind, Transport::FastForward};
            constexpr std::array labels{"Playing tape.", "Tape stopped.", "Rewinding tape.", "Fast forwarding tape."};
            const auto index = unsigned(action) - unsigned(SdlSetting::PlayTape);
            cassette.set_transport(modes[index], tick);
            update_tape_status();
            return labels[index];
        }
        if (action == SdlSetting::ToggleFddProtection) {
            if(drive>=drives.size()) return "Invalid FDD drive.";
            if(drives[drive].reading_sector()) return "FDD is busy; wait for I/O to finish.";
            const bool protect=!terminal.fdd_write_protected[drive];
#ifdef __EMSCRIPTEN__
            if (!protect && !web_media_writable(drive + 1))
                return "Select D88 with browser write permission.";
            if (protect && !web_media_flush(drive + 1))
                return "D88 save failed; disk retained.";
#endif
            if(!protect && !floppy_writable(launch.floppy[drive],images[drive]))
                return "D88 is protected or cannot be opened for writing.";
            if(!drives[drive].set_write_protected(protect)) return "Cannot change FDD protection.";
            terminal.fdd_write_protected[drive]=protect;
#ifdef __EMSCRIPTEN__
            if (web_fd_set_protection(drive+1, protect))
                return protect ? "Temporary D88 protected." : "Temporary D88 writable.";
#endif
            launch.fdd_readonly[drive]=protect;
            preferences.set("fd"+std::to_string(drive+1)+"_write_protect",protect?"1":"0");
            return protect?"FDD write protection ON (read-only).":"FDD write protection OFF (read/write).";
        }
        if (action == SdlSetting::ToggleHddProtection) {
            if (drive >= launch.hdd.size()) return "Invalid HDD drive.";
            if (sasi.busy()) return "HDD is busy; wait for I/O to finish.";
            const bool protect = !launch.hdd_readonly[drive];
#ifdef __EMSCRIPTEN__
            if (!protect && !web_hdd_writable(drive)) return "Select HDD with browser write permission.";
            if (protect && !web_media_flush(drive + 5)) return "HDD save failed; disk retained.";
#endif
            if (!launch.hdd[drive].empty() && !sasi.open(launch.hdd[drive], !protect, drive))
                return "Cannot change HDD protection; previous setting retained.";
            launch.hdd_readonly[drive] = terminal.hdd_write_protected[drive] = protect;
            preferences.set("hd" + std::to_string(drive + 1) + "_write_protect", protect ? "1" : "0");
            return protect ? "HDD write protection ON (read-only)." : "HDD write protection OFF (read/write).";
        }
        if (action == SdlSetting::HardDisk) {
#ifdef __EMSCRIPTEN__
            if (drive >= launch.hdd.size() || sasi.busy()) return "HDD is busy; wait for I/O to finish.";
#endif
            if (sasi_rom.empty()
#ifdef __EMSCRIPTEN__
                && !std::filesystem::exists("/SASI.ROM")
#endif
            ) return "Select a SASI ROM to mount HDD images.";
            const auto path = std::filesystem::u8path(menu_path(value));
            BootSasi probe;
            if (path.empty() || !probe.open(path, !launch.hdd_readonly[drive])) return "Cannot open HDD with the selected write protection.";
#ifdef __EMSCRIPTEN__
            if (!web_media_flush(drive + 5)) return "HDD save failed; disk retained.";
#endif
            launch.hdd[drive] = path;
#ifndef __EMSCRIPTEN__
            terminal.hdd_paths[drive] = std::filesystem::absolute(path);
#endif
            preferences.set("hd" + std::to_string(drive + 1), std::filesystem::absolute(path).u8string());
        } else if (action == SdlSetting::EjectHardDisk) {
            if (drive >= launch.hdd.size() || sasi.busy()) return "HDD is busy; wait for I/O to finish.";
#ifdef __EMSCRIPTEN__
            if (!web_media_flush(drive + 5)) return "HDD save failed; disk retained.";
#else
            // Release the host file now, before clearing the path or staging IPL.
            const auto result = sasi.unmount(drive);
            if (result == BootSasi::UnmountResult::close_error) {
                if (!sasi.open(launch.hdd[drive], !launch.hdd_readonly[drive], drive))
                    return "HDD close failed. Cannot reopen; check file and remount.";
                return "HDD close failed. Disk reopened; verify data.";
            }
            if (result != BootSasi::UnmountResult::ok)
                return "HDD I/O error. Unmount canceled; verify disk.";
#endif
            launch.hdd[drive].clear();
#ifndef __EMSCRIPTEN__
            terminal.hdd_paths[drive].clear();
#endif
            preferences.set("hd" + std::to_string(drive + 1), "");
#ifdef __EMSCRIPTEN__
            web_media_ejected(drive + 5);
#endif
        } else if (action != SdlSetting::IplReset) {
#ifdef MZ2500_SDL_PICO
            if (action == SdlSetting::ToggleHost) {
                terminal.host_enabled = launch.host_enabled = !launch.host_enabled;
                preferences.set("pico_file", launch.host_enabled ? "1" : "0");
            } else {
                terminal.midi_enabled = launch.midi_enabled = !launch.midi_enabled;
                preferences.set("pico_midi", launch.midi_enabled ? "1" : "0");
            }
#else
            return "PICO is unavailable in this build.";
#endif
        }
        reset_requested = true;
#ifndef __EMSCRIPTEN__
        if (action == SdlSetting::EjectHardDisk) return "HDD unmounted. Close menu for IPL reset.";
#endif
        return "IPL reset staged. Close menu to reset.";
    };
    BootAudio audio(true, true);
    audio.set_boot_mode(launch.boot_mode);
    audio.set_crt_15khz(virtual16 || launch.crt_15khz);
    terminal.crt_15khz = virtual16 || launch.crt_15khz;
    terminal.requested_crt_15khz = launch.crt_15khz;
    audio.set_volume(terminal.sound_volume);
#ifndef __EMSCRIPTEN__
    audio.set_output_volume(100, terminal.tape_volume);
#endif
    audio.set_cassette_monitor([&](std::uint64_t sample_tick) {
        const bool compatibility = terminal.uses_compatibility_tape_audio();
        if (compatibility ? !terminal.compatibility_tape_audio : terminal.tape_audio == SdlTapeAudio::Muted)
            return std::array<int, 2>{};
        return cassette.monitor_samples(sample_tick, terminal.tape_audio == SdlTapeAudio::Stereo, compatibility);
    });
    bool playing_audio = terminal.open_audio(audio.rate());
    if (!playing_audio) std::fprintf(stderr, "SDL audio: %s\n", SDL_GetError());
#else
    const auto image = load(argv[2]);
    if (image.size() < 0x2b0) {
        std::fputs("Expected a D88 image.\n", stderr);
        return 2;
    }
    BootFloppy floppy(image);
    BootAudio audio(capture_audio);
#endif
    std::vector<std::uint8_t> ram(256 * 1024);
    std::array<std::uint8_t, 0x1800> text{};
#ifdef MZ2500_SDL
    std::array<std::uint8_t, pcg_size> pcg{};
    unsigned kanji_bank = 0;
    unsigned dictionary_bank = 0;
    unsigned text_mode = 0;
    GraphicsFrame graphics(video_expansion);
    BootRtc rtc(BootAudio::cpu_hz);
    unsigned vertical_scroll = 0;
    unsigned frame_scroll = 0;
    TextDisplayWindow text_display;
    const auto startup_text = VideoTiming::startup_text_window(virtual16 || launch.crt_15khz);
    unsigned text_left = startup_text.left;
    unsigned text_right = startup_text.right;
    unsigned text_top = startup_text.top;
    unsigned text_bottom = startup_text.bottom;
    bool short_font = true;
#endif
    const auto save_text = [&] {
#ifdef MZ2500_SDL
        return true;
#else
        if (argc < 4) return true;
        std::ofstream dump(argv[3], std::ios::binary);
        dump.write(reinterpret_cast<const char*>(text.data()), text.size());
        if (dump) return true;
        std::fputs("failed to write TVRAM dump\n", stderr);
        return false;
#endif
    };
    bool first_sector_verified = false;
    // Initial map sufficient for this ROM's bootstrap. Unused windows are provisional.
    std::array<unsigned, 8> map{0x34, 0x35, 0x36, 0x37, 4, 5, 6, 7};
    bool initial_boot = true;
    unsigned bank = 0;
    unsigned pio_port_a = 0x40;
    unsigned joystick_select = 0x0f;
    unsigned ppi_port_c = 0;
    unsigned text_register = 0;
    unsigned text_origin = 0;
    std::array<std::array<unsigned, 256>, 2> accesses{};
    const bool trace_fdc = std::getenv("MZ2500_TRACE_FDC") != nullptr;
    unsigned instruction = 0;
    unsigned memory_mode = 0;
    const auto compatibility_vram_page = [&](unsigned address) {
        const auto select = pio_port_a & 0xc0;
        if (memory_mode == 3) {
            if (select == 0xc0 && (address >> 12) == 0xd) return 0x38u;
            if (select == 0x80 && address >= 0xc000) return 0x20u;
        } else if (memory_mode == 2) {
            if (select == 0x80) {
                if ((address >> 12) == 0xd) return 0x38u;
                if (address >= 0xe000) return 0x20u;
            } else if (select == 0xc0) {
                if ((address >> 12) == 5) return 0x38u;
                if ((address >> 13) == 3) return 0x20u;
            }
        }
        return 0u;
    };
#ifdef MZ2500_SDL
    unsigned compatibility_bank = 0, compatibility_mask = 0;
    unsigned compatibility_foreground = 7, compatibility_background = 0;
#endif
    bool trace_compat_entry = false;
    bool cpu_wait_pending = false;
    z80_t cpu{};
    auto pins = z80_init(&cpu);
    const auto reset_into_ram = [&] {
        initial_boot = false;
        cpu_wait_pending = false;
        map = {0, 1, 2, 3, 4, 5, 6, 7};
        bank = 0;
        pins = z80_reset(&cpu);
        print_map(map);
    };
    print_map(map);
#ifdef MZ2500_SDL
    // Use the measured reference period rather than a rounded FPS label.
    const bool crt_15khz = virtual16 || launch.crt_15khz;
    const unsigned beam_scale = crt_15khz ? 2 : 1;
    const unsigned frame_clocks = virtual16 ? VideoTiming::virtual_frame_clocks : crt_15khz ? VideoTiming::low_frame_clocks : VideoTiming::reference_frame_clocks;
    unsigned cpu_phase = 0;
#else
    constexpr unsigned frame_clocks = 100000;
#endif
    const unsigned blank_start = frame_clocks - 5000;
    BootInterrupts interrupts;
    BootPit pit;
#ifdef MZ2500_SDL
    VideoTiming timing(frame_clocks, crt_15khz, virtual16);
    unsigned raster_row_height = graphics.raster_row_height();
    unsigned ym_register = 0;
    constexpr unsigned no_pending_bus = 0x100;
    unsigned waiting_page = no_pending_bus;
    unsigned fixed_wait = 0;
    unsigned wait_ticks_cache[3] = {};
    const auto update_wait_ticks = [&] {
        const auto clock = std::min(terminal.z80_clock(), BootAudio::cpu_hz);
        wait_ticks_cache[1] = (BootAudio::cpu_hz + clock - 1) / clock;
        wait_ticks_cache[2] = (2 * BootAudio::cpu_hz + clock - 1) / clock;
    };
    update_wait_ticks();
    bool wait_for_blank = false;
    std::uint64_t ready_tick = 0;
    const auto video_busy = [&](unsigned page, unsigned clock) {
        return page >= 0x38
            ? !timing.text_vblank && !timing.text_hblank(clock)
            : !timing.graphics_vblank && timing.graphics_memory_busy(clock);
    };
    const auto raster_text = [&](std::uint64_t tick) {
        const auto columns = pio_port_a & 0x20 ? 80u : 40u;
        const auto horizontal_origin = (columns == 80 ? 9 : 8) + (crt_15khz ? 2 : 0);
        auto display = text_display;
        display.left = std::clamp((int(text_left) - horizontal_origin) * 8, 0, int(text_width));
        display.right = std::clamp((int(text_right) - horizontal_origin) * 8, 0, int(text_width));
        return RasterText{text.data(), pcg.data(), text_origin, columns, crt_15khz ? vertical_scroll : frame_scroll, text_mode, display,
            short_font, bool((tick / (BootAudio::cpu_hz / 2)) & 1), audio.expanded_palette_selected(), memory_mode,
            memory_mode == 2 ? compatibility_bank >> 1 : compatibility_mask, compatibility_foreground, compatibility_background};
    };
    // Preserve pixels already scanned before changing either the display
    // registers or the backing planes. Use the bus grant time, after WAIT.
    const auto flush_scanout = [&](unsigned clock, std::uint64_t now) {
        unsigned y = std::min(text_height, timing.line * beam_scale);
        unsigned x = y < text_height ? timing.raster_x(clock) : 0;
        // Right blank and the following left blank share a single boundary.
        if (x == text_width) {
            y += beam_scale;
            x = 0;
        }
        terminal.raster_until(raster_text(now), graphics, y, x);
    };
#ifdef __EMSCRIPTEN__
    bool web_stop_at_instruction = false;
    std::vector<std::uint8_t> web_video_buffer;
    const auto web_paint_debugger = [&](unsigned pc, bool show_registers) {
        if (show_registers && web_debug_registers_visible()) {
            char report[512];
            std::snprintf(report, sizeof(report),
                "PC %04X  SP %04X  AF %04X  BC %04X  DE %04X  HL %04X\n"
                "IX %04X  IY %04X  AF' %04X  BC' %04X  DE' %04X  HL' %04X\n"
                "I %02X  R %02X  IM %u  IFF1 %u  IFF2 %u\n\n"
                "MMU 8 KiB blocks\n"
                "0000 %02X  2000 %02X  4000 %02X  6000 %02X\n"
                "8000 %02X  A000 %02X  C000 %02X  E000 %02X",
                pc, unsigned(cpu.sp), unsigned(cpu.af), unsigned(cpu.bc), unsigned(cpu.de), unsigned(cpu.hl),
                unsigned(cpu.ix), unsigned(cpu.iy), unsigned(cpu.af2), unsigned(cpu.bc2), unsigned(cpu.de2),
                unsigned(cpu.hl2), unsigned(cpu.i), unsigned(cpu.r), unsigned(cpu.im), unsigned(cpu.iff1), unsigned(cpu.iff2),
                map[0], map[1], map[2], map[3], map[4], map[5], map[6], map[7]);
            web_debug_registers(report);
        }
        for (unsigned panel = 0; panel < 2; ++panel) {
            const int request = web_debug_video_request(panel);
            const int view = request & 7;
            if (!view) continue;
            if (view <= 2) {
                web_debug_video_pages(panel, 0);
                const bool expanded = view == 1 && graphics.uses_expanded_palette(raster_text(tick).expanded_palette);
                std::array<std::uint8_t, 8 * 3> rgb{};
                if (expanded) {
                    const auto palette = graphics.expanded_text_palette();
                    for (unsigned i = 0; i < palette.size(); ++i)
                        std::copy(palette[i].begin(), palette[i].end(), rgb.begin() + i * 3);
                }
                web_debug_video(panel, view, pcg.data(), pcg.size(), rgb.data(), expanded ? rgb.size() : 0);
                continue;
            }
            const auto state = raster_text(tick);
            const bool compatibility = (state.compatibility_mode & 2) != 0;
            const unsigned count = compatibility ? 0 : view == 3 ? graphics.debug_page_count() :
                SdlTerminal::debug_text_pages(state);
            web_debug_video_pages(panel, count);
            const unsigned selected = unsigned(request) >> 3;
            const unsigned page = selected <= count ? selected : 0;
            const bool expanded = graphics.uses_expanded_palette(state.expanded_palette);
            web_video_buffer.assign(text_width * text_height * 3, 0);
            auto* pixels = web_video_buffer.data();
            if (compatibility) terminal.debug_compatibility_screen(pixels, state, graphics, view == 4);
            else if (view == 3) {
                if (page) graphics.debug_render_page(pixels, page - 1, expanded);
                else graphics.render(pixels, nullptr, expanded);
            } else {
                terminal.debug_render_text(pixels, state, graphics, page);
            }
            web_debug_video(panel, view, pixels, web_video_buffer.size(), nullptr, 0);
        }
    };
#endif
    const auto text_changes_display = [](unsigned reg) {
        return (reg < 13 && reg != 4 && reg != 6) || (reg >= 0x80 && reg < 0x90);
    };
    const auto mapped = [&](unsigned address) -> int {
        const auto compatibility_page = compatibility_vram_page(address);
        if (compatibility_page == 0x38) return 0x38 * 8192 + (address & 0xfff);
        if (compatibility_page == 0x20) return -1;
        const auto page = map[address >> 13];
        return page < 64 ? int(page * 8192 + (address & 8191)) : -1;
    };
    const auto inspect_byte = [&](SdlDebugger::Address addr, int value, bool writing) -> int {
        if (!addr.physical && compatibility_vram_page(addr.value) == 0x20) {
            const unsigned mask = memory_mode == 2 ? 1 : 3;
            const unsigned offset = addr.value & (memory_mode == 2 ? 0x1fff : 0x3fff);
            if (!writing) return graphics.compatibility_byte(compatibility_bank & mask, offset);
            if (value >= 0) graphics.write_compatibility_byte(compatibility_bank & mask, offset, value);
            return 0;
        }
        const auto physical = addr.physical ? addr.value : unsigned(mapped(addr.value));
        const auto page = physical >> 13;
        const auto offset = physical & 8191;
        if (page >= 0x20 && page < 0x34)
            return writing ? (graphics.debug_write(page, offset, value) ? 0 : -1) : graphics.debug_read(page, offset);
        if (page >= 0x34 && page < 0x38)
            return writing ? -1 : rom[(page - 0x34) * 8192 + offset];
        if (page == 0x3a)
            return writing || dictionary.empty() ? -1 : dictionary[dictionary_bank * 8192 + offset];
        if (page == 0x39 && !addr.physical && (kanji_bank & 0x80) && offset < pcg_bank_size)
            return writing ? -1 : font[(kanji_bank & 0x7f) * pcg_bank_size + offset];
        std::uint8_t* byte = nullptr;
        if (page < 0x20) byte = &ram[physical];
        else if (page == 0x38 && offset < text.size()) byte = &text[offset];
        else if (page == 0x39 && offset < pcg.size()) byte = &pcg[offset];
        if (!byte) return -1;
        if (writing && value >= 0) *byte = static_cast<std::uint8_t>(value);
        return *byte;
    };
    SdlDebugger debugger(
        [&](auto addr) { return inspect_byte(addr, 0, false); },
        [&](auto addr, int value) { return inspect_byte(addr, value, true) >= 0; }, mapped);
#if defined(MZ2500_SDL_PICO) && !defined(__EMSCRIPTEN__)
    debugger.pico_status = [&] { return pico.debugger_status(launch.host_enabled, launch.midi_enabled); };
#endif
#ifndef __EMSCRIPTEN__
    open_debugger = [&] { terminal.set_mouse_capture(false);return debugger.open(); };
#endif
    const unsigned active_boot_mode = launch.boot_mode;
    bool active_emm_expansion = launch.emm_expansion;
    const auto snapshot = [&](std::vector<std::uint8_t>& payload, bool restoring, unsigned changed_fd = 0, bool saved_shared_emm = false) {
        StateArchive archive(payload, restoring);
        archive(tick, pins, cpu.step, cpu.addr, cpu.dlatch, cpu.opcode, cpu.hlx_idx,
            cpu.prefix_active, cpu.pins, cpu.int_bits, cpu.pc, cpu.af, cpu.bc, cpu.de,
            cpu.hl, cpu.ix, cpu.iy, cpu.wz, cpu.sp, cpu.ir, cpu.af2, cpu.bc2, cpu.de2,
            cpu.hl2, cpu.im, cpu.iff1, cpu.iff2);
        archive.bytes(ram.data(), ram.size());
        archive(text, pcg, map, initial_boot, first_sector_verified, bank, pio_port_a,
            joystick_select, ppi_port_c, text_register, text_origin, memory_mode,
            kanji_bank, dictionary_bank, text_mode, vertical_scroll, text_display.start,
            text_display.end, text_display.left, text_display.right,
            text_left, text_right, text_top, text_bottom, short_font, compatibility_bank,
            compatibility_mask, compatibility_foreground, compatibility_background,
            fd_drive, sasi_rom_page, hdd_activity_until, cpu_phase, raster_row_height,
            ym_register, waiting_page, fixed_wait, wait_for_blank, ready_tick);
        for (unsigned i = 0; i < drives.size(); ++i) drives[i].snapshot(archive, changed_fd & (1u << i));
        sasi.snapshot(archive);
        emm.snapshot(archive, shared_emm || saved_shared_emm);
        interrupts.snapshot(archive);
        pit.snapshot(archive);
        rtc.snapshot(archive);
        timing.snapshot(archive);
        graphics.snapshot(archive);
        audio.snapshot(archive);
        cassette.snapshot(archive);
        archive.require(tick % frame_clocks == blank_start && cpu.hlx_idx < 3 && cpu.im <= 2 &&
            bank < map.size() && fd_drive < drives.size() && memory_mode <= 3 &&
            dictionary_bank < 32 && sasi_rom_page <= 0xff && cpu_phase < BootAudio::cpu_hz);
        return archive.complete();
    };
    const auto hash_blob = [](const auto& bytes) { return state_hash(bytes.data(), bytes.size()); };
    const std::array firmware{hash_blob(rom), hash_blob(font), hash_blob(dictionary), hash_blob(sasi_rom)};
    std::uint64_t pending_state_digest = 0;
#ifdef __EMSCRIPTEN__
    std::array<std::filesystem::path, 2> hashed_disks;
    std::array<std::uint64_t, 2> disk_hashes{};
#endif
    state_action = [&](bool saving, unsigned slot, bool confirmed) -> const char* {
        if (terminal.z80_clock() > BootAudio::cpu_hz || cpu_wait_pending)
            return "Prototype: state save/load requires 4 or 6 MHz and a completed bus wait.";
        if (reset_requested || ram_reset_requested) return "Close menu to complete reset first.";
#ifdef __EMSCRIPTEN__
        if (web_serial.connected()) return "Disconnect RS-232C before saving or loading a state.";
#endif
#ifdef _WIN32
        if (serial->connected()) return "State save/load unavailable while RS-232C is connected.";
#endif
#ifdef MZ2500_SDL_PICO
        if (const auto* reason = pico.state_busy_reason()) return reason;
#endif
        if (saving && std::any_of(drives.begin(), drives.end(), [](const auto& drive) { return drive.reading_sector(); }))
            return "FDD transfer in progress.";
#ifdef __EMSCRIPTEN__
        if (saving && sasi.transfer_active()) return "HDD transfer in progress.";
#endif
        std::vector<std::uint8_t> identity;
        StateArchive identity_archive(identity, false);
        auto firmware_hashes = firmware;
        auto clock = terminal.z80_clock();
        auto mode = active_boot_mode | (virtual16 ? 0x200u : 0u) | (crt_15khz ? 0x100u : 0u);
        auto video = video_expansion;
        auto m1 = terminal.disable_m1_wait;
        identity_archive(firmware_hashes, clock, mode, video, m1);
        const auto settings_bytes = identity.size();
        std::array<std::uint64_t, 4> fd_hashes{};
        for (unsigned i = 0; i < images.size(); ++i) fd_hashes[i] = hash_blob(images[i]);
        for (unsigned unit = 0; unit < launch.hdd.size(); ++unit) {
            const auto& disk = launch.hdd[unit];
            std::uint64_t size = 0, modified = 0, path_hash = 0;
            if (!disk.empty()) {
                std::error_code error;
                size = std::filesystem::file_size(disk, error);
                if (error) return "Cannot verify mounted HDD.";
#ifdef __EMSCRIPTEN__
                // Imaged files in the browser are read-only and mounted under unique virtual paths.
                if (hashed_disks[unit] != disk) {
                    std::ifstream image(disk, std::ios::binary);
                    if (!image) return "Cannot verify mounted HDD.";
                    std::array<char, 16384> buffer{};
                    std::uint64_t hash = state_hash(nullptr, 0);
                    while (image) {
                        image.read(buffer.data(), buffer.size());
                        for (std::streamsize i = 0; i < image.gcount(); ++i)
                            hash = (hash ^ static_cast<std::uint8_t>(buffer[i])) * 1099511628211ull;
                    }
                    if (!image.eof() || image.bad()) return "Cannot verify mounted HDD.";
                    disk_hashes[unit] = hash;
                    hashed_disks[unit] = disk;
                }
                path_hash = disk_hashes[unit];
#else
                modified = std::filesystem::last_write_time(disk, error).time_since_epoch().count();
                if (error) return "Cannot verify mounted HDD.";
                const auto path = std::filesystem::absolute(disk, error).lexically_normal().u8string();
                if (error) return "Cannot verify mounted HDD.";
                path_hash = state_hash(reinterpret_cast<const std::uint8_t*>(path.data()), path.size());
#endif
            }
            bool readonly = launch.hdd_readonly[unit];
            identity_archive(size, modified, path_hash, readonly);
        }
        auto tape = cassette.media_identity(state_hash);
        identity_archive(tape);
        const auto media = hash_blob(identity);
        const auto legacy_hash = [&](bool expanded) {
            std::vector<std::uint8_t> legacy;
            StateArchive legacy_archive(legacy, false);
            legacy_archive(firmware_hashes, clock, mode, expanded, video, m1, fd_hashes);
            legacy.insert(legacy.end(), identity.begin() + settings_bytes, identity.end());
            return hash_blob(legacy);
        };
        const unsigned pico_config = (launch.host_enabled ? 1u : 0u) | (launch.midi_enabled ? 2u : 0u);
        constexpr std::uint64_t legacy_format = 0x0130353254535a4dull;
        constexpr std::uint64_t format = 0x0230353254535a4dull;
        constexpr std::uint64_t max_snapshot = 2 * 1024 * 1024;
        std::vector<std::uint8_t> payload;
        std::array<std::uint64_t, 6> config{};
        const auto state_digest = [&] {
            return hash_blob(payload) ^ state_hash(reinterpret_cast<const std::uint8_t*>(config.data()), sizeof(config));
        };
        if (saving) {
            if (!snapshot(payload, false)) return "Cannot save current machine state.";
            const auto size = std::uint64_t(payload.size());
            config = {fd_hashes[0], fd_hashes[1], fd_hashes[2], fd_hashes[3],
                active_emm_expansion ? 1024u : 640u, pico_config | (shared_emm ? 4u : 0u)};
            const std::array<std::uint64_t, 4> header{format, media, size, state_digest()};
            if (!state_slots.save(slot, [&](std::ostream& out) {
                out.write(reinterpret_cast<const char*>(header.data()), sizeof(header));
                out.write(reinterpret_cast<const char*>(config.data()), sizeof(config));
                out.write(reinterpret_cast<const char*>(payload.data()), payload.size());
                return bool(out);
            })) return "Cannot write state slot.";
#ifndef __EMSCRIPTEN__
            terminal.state_labels[slot] = state_slots.label(slot);
#endif
            return "State saved.";
        }
        auto input = state_slots.open(slot);
        if (!input) return "State slot is empty or unavailable.";
        std::array<std::uint64_t, 4> header{};
        if (!input.read(reinterpret_cast<char*>(header.data()), sizeof(header)) ||
            (header[0] != format && header[0] != legacy_format) || header[2] > max_snapshot)
            return "Invalid or unsupported state file.";
        unsigned changed_fd = 0;
        bool saved_expansion = active_emm_expansion;
        unsigned saved_pico = pico_config;
        bool saved_shared_emm = false;
        if (header[0] == format) {
            if (!input.read(reinterpret_cast<char*>(config.data()), sizeof(config)) ||
                (config[4] != 640 && config[4] != 1024) || config[5] > 7)
                return "Invalid state configuration.";
            if (header[1] != media) return "State requires matching HDD, tape, ROM and machine settings.";
            for (unsigned i = 0; i < fd_hashes.size(); ++i)
                if (config[i] != fd_hashes[i]) changed_fd |= 1u << i;
            saved_expansion = config[4] == 1024;
            saved_pico = static_cast<unsigned>(config[5]) & 3;
            saved_shared_emm = (config[5] & 4) != 0;
        } else if (header[1] == legacy_hash(false)) saved_expansion = false;
        else if (header[1] == legacy_hash(true)) saved_expansion = true;
        else return "Older state requires matching media and machine settings.";
        payload.resize(static_cast<std::size_t>(header[2]));
        if (!input.read(reinterpret_cast<char*>(payload.data()), payload.size()) ||
            input.peek() != std::char_traits<char>::eof() ||
            (header[0] == format ? state_digest() : hash_blob(payload)) != header[3])
            return "State file is incomplete or corrupt.";
        if (confirmed && pending_state_digest != header[3]) return "State changed. Select the slot again.";
        if (!confirmed) {
            if (shared_emm || saved_shared_emm)
                terminal.state_confirmations.push_back("Shared EMM: keep the currently mounted EMM contents");
            if (changed_fd) {
                std::string line = "Different FD:";
                for (unsigned i = 0; i < fd_hashes.size(); ++i)
                    if (changed_fd & (1u << i)) line += " FD" + std::to_string(i + 1);
                terminal.state_confirmations.push_back(line + " | use currently mounted disks");
            }
            if (saved_pico != pico_config) {
                std::string line = "Different PICO:";
                if ((saved_pico ^ pico_config) & 1) line += " FILE";
                if ((saved_pico ^ pico_config) & 2) line += " MIDI";
                terminal.state_confirmations.push_back(line + " | keep the current EXT settings");
            }
            if (saved_expansion != active_emm_expansion)
                terminal.state_confirmations.push_back(saved_expansion ? "Different EMM: 640 KiB -> 1 MiB (saved capacity)"
                    : "Different EMM: 1 MiB -> 640 KiB (saved capacity)");
            if (!terminal.state_confirmations.empty()) {
                pending_state_digest = header[3];
                return "Confirm configuration changes.";
            }
        }
        std::vector<std::uint8_t> backup;
        if (!snapshot(backup, false)) return "Cannot preserve current machine state.";
        const auto set_emm_capacity = [&](bool expanded) { emm.set_capacity(expanded ? 1024 : 640); };
        set_emm_capacity(saved_expansion);
        if (!snapshot(payload, true, changed_fd, saved_shared_emm)) {
            set_emm_capacity(active_emm_expansion);
            snapshot(backup, true);
            return "Invalid machine state.";
        }
        boot_keys.cancel();
        if (saved_expansion != active_emm_expansion || launch.emm_expansion != saved_expansion) {
            active_emm_expansion = launch.emm_expansion = terminal.emm_expansion = saved_expansion;
            preferences.set("emm_expansion", saved_expansion ? "1" : "0");
#ifdef __EMSCRIPTEN__
            web_set_emm_expansion(saved_expansion);
#endif
        }
#ifdef MZ2500_SDL_PICO
        if (pico_used) pico.reset_for_state_load();
        pico_base_us = pico_last_us;
        pico_base_tick = tick;
#endif
        audio.clear_samples();
        emm_activity_frames = 0;
        emm.take_activity();
        terminal.reset_machine_output();
        update_tape_status();
#ifdef __EMSCRIPTEN__
        return "State loaded.";
#else
        return "State loaded. Close menu to resume.";
#endif
    };
#endif
#ifdef MZ2500_SDL
#if defined(_WIN32)
    const auto active_sio=[&]() -> WindowsSerial& {return *serial;};
#elif defined(__EMSCRIPTEN__)
    const auto active_sio=[&]() -> WebSerial& {return web_serial;};
#else
    SerialSio<LocalSerialTransport> local_serial;
    const auto active_sio=[&]() -> SerialSio<LocalSerialTransport>& {return local_serial;};
#endif
#endif
    for (;; ++tick) {
#ifndef MZ2500_SDL
        if (tick == (continue_boot ? 120000000 : 60000000)) break;
#endif
#ifdef MZ2500_SDL
        active_sio().mouse.selected=audio.mouse_selected();
        active_sio().advance(tick);
        if(tick%6000==0){
            terminal.mouse_snapshot=IocsMouseSnapshot::read(ram,memory_mode<2);
            if(terminal.synchronize_mouse_session())active_sio().mouse.release();
            if(tick%102000==0)terminal.update_mouse_snapshot(terminal.mouse_snapshot);
            active_sio().mouse.absolute_ready=[&]{return !terminal.mouse_iocs || (terminal.mouse_snapshot.valid && terminal.mouse_position_ready);};
            active_sio().mouse.absolute_input=[&](int& x,int& y){
                terminal.mouse_snapshot=IocsMouseSnapshot::read(ram,memory_mode<2);
                return terminal.absolute_mouse_correction(x,y);
            };
            const auto input=terminal.take_mouse_input();if(terminal.mouse_captured())active_sio().mouse.move(input[0],input[1],unsigned(input[2]));else active_sio().mouse.release();}
#endif
        const auto frame_clock = tick % frame_clocks;
#if defined(MZ2500_SDL) && defined(_WIN32)
        if (serial->connected() && tick % (BootAudio::cpu_hz / 10000) == 0) serial->poll(tick);
#endif
#ifdef __EMSCRIPTEN__
        if (tick % (BootAudio::cpu_hz / 10000) == 0) web_serial.poll(tick);
#endif
#ifdef MZ2500_SDL
        auto& floppy = drives[fd_drive];
#endif
#ifdef MZ2500_SDL_PICO
        const auto pico_us = pico_base_us + (tick - pico_base_tick) / (BootAudio::cpu_hz / 1000000);
        if (pico_used && tick % (BootAudio::cpu_hz / 1000) == 0) {
            pico_last_us = pico_us;
            pico.pump(pico_us);
        }
#endif
#ifdef MZ2500_SDL
        if (frame_clock == 0) {
            raster_row_height = graphics.raster_row_height();
            // At 24 kHz a temporary R9 change during active display does not
            // shift the middle of the picture (TXSC03). Sample once per frame.
            frame_scroll = vertical_scroll;
        }
        if (timing.starts_line(frame_clock)) {
            // GDEVS/GDEVE count picture rows, the beam counts scan lines: a row
            // of a 200-line picture takes two of them.
            auto window = graphics.display_window();
            window.top = std::min(text_height, window.top * raster_row_height) / beam_scale;
            window.bottom = std::min(text_height, window.bottom * raster_row_height) / beam_scale;
            timing.begin_line(frame_clock, {text_top, text_bottom, text_left, text_right}, window);
            if (timing.line == window.bottom) {
                interrupts.crtc_blank_start();
                graphics.complete_clear();
            } else if (timing.line == window.top) {
                interrupts.crtc_blank_end();
            }
            for (unsigned sub=0; sub<beam_scale; ++sub) {
                const unsigned output_line = timing.line * beam_scale + sub;
                if (output_line < text_height && output_line % raster_row_height == 0)
                    graphics.begin_row(output_line / raster_row_height);
            }
        }
#else
        const bool vertical_blank = frame_clock >= blank_start;
        if (frame_clock == 0) interrupts.crtc_blank_end();
        if (frame_clock == blank_start) interrupts.crtc_blank_start();
#endif
#ifdef __EMSCRIPTEN__
        if (frame_clock == blank_start) {
            if (web_debug_command() == 1) web_stop_at_instruction = true;
            web_paint_debugger(cpu.pc, true);
        }
#endif
        if (!initial_boot && frame_clock == blank_start) {
#ifdef MZ2500_SDL
#ifdef __EMSCRIPTEN__
            const unsigned levels = web_audio_levels(terminal.uses_compatibility_tape_audio());
            audio.set_output_volume(levels & 0xff, (levels >> 8) & 0xff);
            terminal.tape_audio = SdlTapeAudio((levels >> 16) & 3);
            terminal.compatibility_tape_audio = (levels & (1u << 18)) != 0;
#endif
            // Mix elapsed tape audio before moving the transport's time reference.
            audio.advance(tick);
            cassette.advance(tick);
            update_tape_status();
            if (playing_audio && terminal.realtime() && !terminal.queue_audio(audio.samples())) {
                std::fprintf(stderr, "SDL audio: %s\n", SDL_GetError());
                playing_audio = false;
            }
            audio.clear_samples();
            for (unsigned drive = 0; drive < drives.size(); ++drive)
                terminal.set_disk_activity(drive, drives[drive].active(tick));
            if (emm.take_activity()) emm_activity_frames = 6;
            terminal.set_emm_activity(emm_activity_frames != 0);
            if (emm_activity_frames) --emm_activity_frames;
            const auto hdd_activity = sasi.take_activity();
            for (unsigned unit = 0; unit < hdd_activity_until.size(); ++unit) {
                if (hdd_activity & (1u << unit)) hdd_activity_until[unit] = tick + BootAudio::cpu_hz / 10;
                terminal.set_disk_activity(drives.size() + unit, tick < hdd_activity_until[unit]);
            }
            if (trace_cmt && previous_tape_state != cassette.transport_label()) {
                previous_tape_state = cassette.transport_label();
                log_cmt("TRANSPORT", 0);
            }
#ifdef __EMSCRIPTEN__
            std::array<char, 96> web_path{};
            const int media_slot = web_media_next(web_path.data(), int(web_path.size()));
            if (media_slot >= 1 && media_slot <= 4) {
                const unsigned drive = unsigned(media_slot - 1);
                const int action = web_fd_action(media_slot);
                if (drives[drive].writing_sector()) {
                    web_media_complete(false, "FDD is writing. Retry after I/O finishes.");
                } else if (action == -2) {
                    web_media_complete(true, "D88 snapshot ready.");
                } else {
                    bool ready = true;
                    if (action > 0) {
                        // MEMFS has no hard links. Write to a fresh private path before mounting.
                        const auto image = blank_floppy_image(action == 2);
                        std::ofstream file(web_path.data(), std::ios::binary);
                        file.write(reinterpret_cast<const char*>(image.data()), image.size());
                        file.close();
                        ready = bool(file);
                    }
                    const bool mounted = ready && mount_floppy(drive, action == -1 ? nullptr : web_path.data());
                    web_media_complete(mounted, mounted ? (action == -1 ? "FD ejected." : "FD mounted.") :
                        "Cannot change this D88 image.");
                    if (mounted && action != -1) update_web_floppy_name(drive);
                }
            } else if (media_slot == 5 || media_slot == 6) {
                const auto* status = apply_setting(SdlSetting::HardDisk, unsigned(media_slot - 5), web_path.data());
                web_media_complete(reset_requested, reset_requested ? "HDD mounted. Restarting IPL." : status);
                if (reset_requested) {
                terminal.slash_ime.select(false);
                    const auto unit = unsigned(media_slot - 5);
                    launch.hdd_readonly[unit] = terminal.hdd_write_protected[unit] = !web_hdd_writable(unit);
                }
            } else if (media_slot == 7) {
                const auto* status = apply_setting(SdlSetting::InsertTape, 0, web_path.data());
                web_media_complete(preferences.get("cmt") == web_path.data(), status);
            } else if (media_slot == 8) {
                reset_requested = true;
                web_media_complete(true, "Restarting IPL.");
            } else if (media_slot == 9) {
                const bool writing = sasi.busy() || std::any_of(drives.begin(), drives.end(),
                    [](const auto& drive) { return drive.writing_sector(); });
                if (!writing) {
                    if (web_media_remove(0)) {
                        if (shared_emm) web_emm_sync(emm.standard_data(), BootEmm::standard_bytes, 2);
                        return 0;
                    }
                    web_media_complete(false, "Media save failed. Changes retained; retry.");
                }
            }
#endif
#ifdef __EMSCRIPTEN__
            if (!active_boot_mode)
                shared_emm = web_emm_sync(emm.standard_data(), BootEmm::standard_bytes, 0) != 0;
            if (const int request = web_compat_boot_request())
                web_compat_boot_result(apply_setting(SdlSetting::CompatBootOnce, unsigned(request - 1), nullptr));
            if (const int request = web_state_next()) {
                const unsigned slot = (request & 15) - 1;
                terminal.state_confirmations.clear();
                const auto* result = state_action((request & 16) != 0, slot, (request & 32) != 0);
                std::string warnings;
                for (const auto& line : terminal.state_confirmations) warnings += line + "\n";
                terminal.state_confirmations.clear();
                web_state_complete(result, warnings.empty() ? nullptr : warnings.c_str());
            }
#endif
#ifdef __EMSCRIPTEN__
            terminal.set_frame_skip(EM_ASM_INT({ return Module.frameSkip ? Module.frameSkip() : 0; }));
#else
            const auto previous_skip = terminal.frame_skip();
            const auto previous_scale = terminal.window_scale_percent();
#endif
            const auto previous_speed = terminal.execution_speed();
            const auto previous_disable_m1_wait = terminal.disable_m1_wait;
            const auto previous_mouse_iocs=terminal.mouse_iocs;
            const auto previous_clock = terminal.z80_clock();
#ifdef __EMSCRIPTEN__
            if (const auto request = web_timing_request()) {
                const unsigned clock = (request & 255) * 1000000;
                const unsigned speed = request >> 8;
                const bool valid_clock = clock == 4000000 || clock == 6000000 || clock == 8000000 ||
                    clock == 12000000 || clock == 16000000 || clock == 24000000;
                const bool valid_speed = speed == 0 || speed == 50 || speed == 100 || speed == 200 || speed == 400;
                if (valid_clock && valid_speed) {
#ifdef MZ2500_SDL_PICO
                    terminal.set_timing(clock, speed, pico.has_midi());
#else
                    terminal.set_timing(clock, speed, false);
#endif
                }
            }
#endif
            const auto previous_volume = terminal.sound_volume;
#ifndef __EMSCRIPTEN__
            const auto previous_tape_volume = terminal.tape_volume;
#endif
            const auto previous_tape_audio = terminal.tape_audio;
            const auto previous_data_audio = terminal.compatibility_tape_audio;
            const int previous_monitor_mode = terminal.white_monitor ? 2 : terminal.green_monitor ? 1 : 0;
            terminal.update_share_drive(memory_mode < 2 ? slash_drive(ram) : SlashDrive::Unknown);
            terminal.slash_ime.select(memory_mode<2 && SlashIme::compatible(ram));
#ifdef __EMSCRIPTEN__
            auto& ime = terminal.slash_ime;
            std::array<uint8_t, 1024> input;
            const int count = web_ime_input(ime.available, input.data(), input.size() - ime.bytes.size());
            if (count < 0) ime.bytes.clear();
            else if (count > 0 && count <= int(input.size() - ime.bytes.size())) {
                ime.bytes.insert(ime.bytes.end(), input.begin(), input.begin() + count);
                ime.last = SDL_GetTicks();
            }
            ime.enqueue_keyboard(ram, cpu.iff1 != 0);
#endif
            const auto result = terminal.frame(raster_text(tick), graphics,
                frame_clocks, BootAudio::cpu_hz, mount_floppy, apply_setting
#ifndef __EMSCRIPTEN__
                , [&](const SDL_Event& event) { return debugger.handle(event); }
#endif
                );
#ifndef __EMSCRIPTEN__
            debugger.paint(cpu, cpu.pc, map, raster_text(tick), graphics, terminal);
#endif
#ifdef __EMSCRIPTEN__
            terminal.begin_web_keyboard_frame();
            while (const int transition = web_keyboard_input()) terminal.web_key(transition);
            virtual_joystick = web_joystick_input();
            const auto web_joystick = joystick_buttons(0) | (joystick_buttons(1) << 6);
            if (web_joystick != previous_web_joystick) {
                web_joystick_state(web_joystick);
                previous_web_joystick = web_joystick;
            }
            if (joystick_reads != previous_joystick_reads) {
                web_joystick_reads(joystick_reads);
                previous_joystick_reads = joystick_reads;
            }
#endif
            if (previous_volume != terminal.sound_volume) {
                audio.set_volume(terminal.sound_volume);
                preferences.set("sound_volume", std::to_string(terminal.sound_volume));
            }
#ifndef __EMSCRIPTEN__
            if (previous_tape_volume != terminal.tape_volume) {
                audio.set_output_volume(100, terminal.tape_volume);
                preferences.set("tape_volume", std::to_string(terminal.tape_volume));
            }
#endif
            const int monitor_mode = terminal.white_monitor ? 2 : terminal.green_monitor ? 1 : 0;
            if (previous_monitor_mode != monitor_mode) {
#ifdef __EMSCRIPTEN__
                web_set_monitor_mode(monitor_mode);
#else
                preferences.set("monitor_mode", std::to_string(monitor_mode));
#endif
            }
            if (previous_tape_audio != terminal.tape_audio || previous_data_audio != terminal.compatibility_tape_audio) {
#ifdef __EMSCRIPTEN__
                web_set_tape_audio(unsigned(terminal.tape_audio), terminal.compatibility_tape_audio);
#else
                preferences.set("tape_audio", std::to_string(unsigned(terminal.tape_audio)));
                preferences.set("compatibility_tape_audio", terminal.compatibility_tape_audio ? "1" : "0");
#endif
            }
            if (previous_clock != terminal.z80_clock()) {
                update_wait_ticks();
                launch.clock = terminal.z80_clock();
                preferences.set("clock", std::to_string(launch.clock));
            }
#ifndef __EMSCRIPTEN__
            if (previous_scale != terminal.window_scale_percent())
                preferences.set("window_scale_percent", std::to_string(terminal.window_scale_percent()));
            if (previous_skip != terminal.frame_skip())
                preferences.set("frame_skip", std::to_string(terminal.frame_skip()));
#endif
            if (previous_speed != terminal.execution_speed()) {
                launch.speed = terminal.execution_speed();
                preferences.set("speed", std::to_string(launch.speed));
            }
            if(previous_mouse_iocs!=terminal.mouse_iocs)preferences.set("mouse_coordinates",terminal.mouse_iocs?"iocs":"relative");
            if (previous_disable_m1_wait != terminal.disable_m1_wait)
                preferences.set("disable_m1_wait", terminal.disable_m1_wait ? "1" : "0");
            if (launch.joystick_enabled != terminal.joystick_enabled()) {
                launch.joystick_enabled = terminal.joystick_enabled();
                preferences.set("joystick", launch.joystick_enabled ? "1" : "0");
            }
            for (unsigned player = 0; player < launch.joystick_devices.size(); ++player) {
                const auto& selected = terminal.joystick_preferences()[player];
                if (launch.joystick_devices[player] == selected) continue;
                launch.joystick_devices[player] = selected;
                preferences.set("joy" + std::to_string(player + 1), selected);
            }
            if (preferences.needs_save() && !settings_save_failed && !preferences.save()) {
                settings_save_failed = true;
                std::fputs("Could not save mz2500-sdl.ini next to the executable.\n", stderr);
            }
            if (result == 0) {
#ifdef __EMSCRIPTEN__
                if (!web_media_flush(0)) continue;
#endif
                return 0;
            }
            if (reset_requested || ram_reset_requested) {
                terminal.feed.cancel();
#ifdef __EMSCRIPTEN__
                EM_ASM({Module.feedProgress(0,0);});
#endif
            }
            if (reset_requested) {
#ifdef __EMSCRIPTEN__
                web_ime_input(0, nullptr, 0);
                terminal.slash_ime.select(false);
                if (shared_emm) web_emm_sync(emm.standard_data(), BootEmm::standard_bytes, 2);
#endif
                return sdl_restart;
            }
            if (ram_reset_requested) {
#ifdef __EMSCRIPTEN__
                web_ime_input(0, nullptr, 0);
#endif
                terminal.slash_ime.select(false);
                ram_reset_requested = false;
                waiting_page = no_pending_bus;
#ifndef __EMSCRIPTEN__
                debugger.reset_execution_tracking();
#endif
                std::puts("RESET: CPU restarts in RAM");
                reset_into_ram();
            }
            if (result < 0) {
                std::fprintf(stderr, "SDL: %s\n", SDL_GetError());
                return 1;
            }
#else
            if (continue_boot && first_sector_verified && has_slash_prompt(text, text_origin)) {
                std::printf("SLASH prompt reached at clock %llu\n", static_cast<unsigned long long>(tick));
                audio.advance(tick);
                if (capture_audio && !audio.save(argv[5])) {
                    std::fputs("failed to write audio capture\n", stderr);
                    return 1;
                }
                return save_text() ? 0 : 1;
            }
#endif
        }
        if (pit.advance(tick)) interrupts.pit_tick();
        if (audio.timer_due(tick)) audio.advance(tick);
#ifdef MZ2500_SDL
        // One reference tick always advances peripherals by 1/6 MHz.
        // Turbo CPU slots never accumulate while the video bus is stalled.
        const auto reference_cpu_clock = terminal.z80_clock();
        unsigned cpu_slots = 1;
        if (reference_cpu_clock > BootAudio::cpu_hz) {
            cpu_phase += reference_cpu_clock;
            cpu_slots = cpu_phase / BootAudio::cpu_hz;
            cpu_phase %= BootAudio::cpu_hz;
        }
        for (unsigned cpu_slot = 0; cpu_slot < cpu_slots; ++cpu_slot) {
        if (waiting_page != no_pending_bus) {
            if (cpu_wait_pending) {
                cpu_wait_pending = false;
            } else {
            if (wait_for_blank) {
                if (video_busy(waiting_page, frame_clock)) break;
                wait_for_blank = false;
                ready_tick = tick + fixed_wait;
            }
            if (tick < ready_tick) break;
            }
            waiting_page = no_pending_bus;
        } else
#endif
        {
#ifdef MZ2500_SDL
            if (reference_cpu_clock <= BootAudio::cpu_hz) {
                cpu_phase += reference_cpu_clock;
                if (cpu_phase < BootAudio::cpu_hz) continue;
                cpu_phase -= BootAudio::cpu_hz;
            }
#endif
            bool irq_pending = interrupts.pending();
#if defined(MZ2500_SDL) && !defined(_WIN32) && !defined(__EMSCRIPTEN__)
            irq_pending=local_serial.interrupt_pending()||(irq_pending&&!local_serial.interrupt_in_service());
#endif
#if defined(MZ2500_SDL) && defined(_WIN32)
            irq_pending = serial->interrupt_pending() ||
                (irq_pending && !serial->interrupt_in_service());
#endif
#ifdef __EMSCRIPTEN__
            irq_pending = web_serial.interrupt_pending() ||
                (irq_pending && !web_serial.interrupt_in_service());
#endif
            if (irq_pending) pins |= Z80_INT;
            else pins &= ~Z80_INT;
            pins = z80_tick(&cpu, pins);
#if defined(MZ2500_SDL) && !defined(_WIN32) && !defined(__EMSCRIPTEN__)
            if(pins&Z80_RETI)local_serial.reti();
#endif
#if defined(MZ2500_SDL) && defined(_WIN32)
            if (pins & Z80_RETI) serial->reti();
#endif
#ifdef __EMSCRIPTEN__
            if (pins & Z80_RETI) web_serial.reti();
#endif
#ifdef __EMSCRIPTEN__
            if ((web_stop_at_instruction || debugger.has_breakpoints()) &&
                z80_opdone(&cpu) && (pins & Z80_MREQ) &&
                (web_stop_at_instruction || debugger.matches_breakpoint(Z80_GET_ADDR(pins)))) {
                const unsigned pc = Z80_GET_ADDR(pins);
                terminal.debugger_pause_audio();
                web_debug_paused(1, pc);
                if (const auto io = debugger.take_access_hit(); !io.empty())
                    web_debug_terminal_output(("Paused after " + io + "\n").c_str());
                while (true) {
                    web_paint_debugger(pc, true);
                    char line[256];
                    if (web_debug_terminal_next(line, sizeof(line)))
                        web_debug_terminal_output(debugger.run_web_command(line, pc).c_str());
                    const int command = web_debug_command();
                    if (command == 2 || command == 3) {
                        web_stop_at_instruction = command == 3;
                        if (command == 2) web_debug_paused(0, pc);
                        break;
                    }
                    emscripten_sleep(16);
                }
            }
#endif
#if defined(MZ2500_SDL) && !defined(__EMSCRIPTEN__)
            if (z80_opdone(&cpu) && (pins & Z80_MREQ) && debugger.boundary(Z80_GET_ADDR(pins), cpu.sp)) {
                terminal.debugger_pause_audio();
                while (debugger.stopped()) {
                    const auto stopped_display = raster_text(tick);
                    if (!terminal.debugger_present(stopped_display, graphics)) {
                        std::fprintf(stderr, "SDL debugger display: %s\n", SDL_GetError());
                        return 1;
                    }
                    debugger.paint(cpu, Z80_GET_ADDR(pins), map, stopped_display, graphics, terminal);
                    SDL_Event event;
                    SdlTerminal::wait_event(event);
                    if (event.type == SDL_QUIT) return 0;
                    if (!debugger.handle(event) && event.type == SDL_WINDOWEVENT &&
                        event.window.event == SDL_WINDOWEVENT_CLOSE) return 0;
                }
            }
#endif
#ifdef MZ2500_SDL
            if ((pins & Z80_MREQ) && (pins & (Z80_RD | Z80_WR))) {
                const auto address = Z80_GET_ADDR(pins);
                const auto compatibility_page = compatibility_vram_page(address);
                const auto page = compatibility_page ? compatibility_page : map[address >> 13];
                const bool video_access = (page >= 0x20 && page <= 0x33) || page == 0x38 || page == 0x39;
                // At 6 MHz, M1 has a fixed wait even when fetching from RAM or IPL ROM.
                const bool opcode_wait = !terminal.disable_m1_wait && (pins & Z80_M1) && terminal.z80_clock() >= 6000000;
                // At 4 MHz the virtual profile only adds WAIT after contention.
                const bool free_access = virtual16 && reference_cpu_clock == 4000000 &&
                    compatibility_page == 0x20 && !video_busy(page, frame_clock);
                if ((video_access && !free_access) || opcode_wait) {
                    // Keep the bus request pending. The access is performed once,
                    // while device clocks continue through contention and fixed waits.
                    waiting_page = page;
                    if (!video_access && reference_cpu_clock > BootAudio::cpu_hz) {
                        // A RAM/ROM M1 wait consumes one CPU slot, not one reference tick.
                        cpu_wait_pending = true;
                        continue;
                    }
                    fixed_wait = pins & Z80_M1 ? 1 : (page == 0x39 || (page >= 0x30 && page <= 0x33) ? 2 : 1);
                    // The rounded WAIT values are refreshed when the clock setting changes.

                    fixed_wait = wait_ticks_cache[fixed_wait];
                    wait_for_blank = video_access && video_busy(page, frame_clock);
                    ready_tick = tick + fixed_wait;
                    break;
                }
            }
#endif
        }
        const auto address = Z80_GET_ADDR(pins);
        if ((pins & (Z80_IORQ | Z80_M1)) == (Z80_IORQ | Z80_M1)) {
#ifdef __EMSCRIPTEN__
            const unsigned vector = web_serial.interrupt_pending() ?
                web_serial.acknowledge() : interrupts.acknowledge();
            Z80_SET_DATA(pins, vector);
#elif defined(MZ2500_SDL) && defined(_WIN32)
            const unsigned vector = serial->interrupt_pending() ?
                serial->acknowledge() : interrupts.acknowledge();
            Z80_SET_DATA(pins, vector);
#else
#if defined(MZ2500_SDL) && !defined(_WIN32) && !defined(__EMSCRIPTEN__)
            Z80_SET_DATA(pins,local_serial.interrupt_pending()?local_serial.acknowledge():interrupts.acknowledge());
#else
            Z80_SET_DATA(pins, interrupts.acknowledge());
#endif
#endif
        } else if (pins & Z80_MREQ) {
#ifdef MZ2500_SDL
            if ((pins & Z80_WR) || ((pins & Z80_RD) && !(pins & Z80_M1)))
                debugger.observe_memory((pins & Z80_WR) != 0, address);
#endif
            if ((pins & (Z80_M1 | Z80_RD)) == (Z80_M1 | Z80_RD)) {
                instruction = address;
#ifdef MZ2500_SDL
                if(address==0x18 && map[0]==0 && memory_mode<2 && terminal.slash_ime.inkey(cpu,ram,mapped)){
                    Z80_SET_DATA(pins,0xc9);
                    continue;
                }
#endif
                if (trace_compat_entry && address == 0) {
                    trace_compat_entry = false;
                    std::printf("Compatibility entry: PC=0000 RAM opcode=%02X\n", unsigned(ram[0]));
                }
            }
            const auto page = map[address >> 13];
            const unsigned offset = address & 8191;
            const auto compatibility_page = compatibility_vram_page(address);
            const bool compat_text = compatibility_page == 0x38;
            // Ordinary RAM reads do not need the video/ROM dispatch chain.
            if (compatibility_page == 0 && page < 32 && (pins & Z80_RD)) {
                Z80_SET_DATA(pins, ram[page * 8192 + offset]);
            } else if (compat_text || (page == 0x38 && offset < text.size())) {
                const auto text_offset = compat_text ? address & 0xfff : offset;
                if (pins & Z80_RD) {
                    Z80_SET_DATA(pins, text[text_offset]);
                } else if (pins & Z80_WR) {
#ifdef MZ2500_SDL
                    // Preserve pixels already scanned before changing character data or attributes.
                    if (memory_mode < 2 && !compat_text && !initial_boot && frame_clock < blank_start && text[text_offset] != Z80_GET_DATA(pins))
                        flush_scanout(frame_clock, tick);
#endif
                    text[text_offset] = Z80_GET_DATA(pins);
                }
#ifdef MZ2500_SDL
            } else if (compatibility_page == 0x20) {
                const unsigned bank_mask = memory_mode == 2 ? 1 : 3;
                const unsigned graphics_offset = address & (memory_mode == 2 ? 0x1fff : 0x3fff);
                if (pins & Z80_RD) {
                    Z80_SET_DATA(pins, graphics.compatibility_byte(compatibility_bank & bank_mask, graphics_offset));
                } else if (pins & Z80_WR) {
                    graphics.write_compatibility_byte(compatibility_bank & bank_mask, graphics_offset, Z80_GET_DATA(pins));
                }
            } else if (page >= 0x20 && page <= 0x33) {
                if (pins & Z80_RD) {
                    Z80_SET_DATA(pins, graphics.read(page, offset));
                } else if (pins & Z80_WR) {
                    if (!initial_boot && frame_clock < blank_start)
                        flush_scanout(frame_clock, tick);
                    graphics.write(page, offset, Z80_GET_DATA(pins));
                }
            } else if (page == 0x3a) {
                if (pins & Z80_RD) {
                    const auto value = dictionary.empty() ? 0xff : dictionary[dictionary_bank * 8192 + offset];
                    Z80_SET_DATA(pins, value);
                }
            } else if (page == 0x39) {
                const bool rom_window = offset < pcg_bank_size && (kanji_bank & 0x80);
                if (pins & Z80_RD) {
                    const auto value = rom_window ? font[(kanji_bank & 0x7f) * pcg_bank_size + offset] : pcg[offset];
                    Z80_SET_DATA(pins, value);
                } else if ((pins & Z80_WR) && !rom_window) {
                    if (memory_mode < 2 && !initial_boot && frame_clock < blank_start && pcg[offset] != Z80_GET_DATA(pins))
                        flush_scanout(frame_clock, tick);
                    pcg[offset] = Z80_GET_DATA(pins);
                }
#endif
            } else if (pins & Z80_RD) {
                auto value = page >= 0x34 && page <= 0x37
                    ? rom[(page-0x34)*8192+offset]
                    : page < 32 ? ram[page*8192+offset] : 0xff;
#ifdef MZ2500_SDL
                if (address == mzt_gate && page == 0x35 && address >= 0x6001 && address < 0x7000 &&
                    instruction == address-1 && map[7] == 15 && ram[0x1f100] == 4-active_boot_mode &&
                    rom[address-0x4001] == 0x3e && !value && cassette.load_boot_record(ram, tick))
                    value = 1;
#endif
                Z80_SET_DATA(pins, value);
            } else if ((pins & Z80_WR) && page < 32) {
                const auto physical = page*8192+offset;
                ram[physical] = Z80_GET_DATA(pins);
#ifdef MZ2500_SDL
                if (terminal.tracing_break() && physical >= 0x08c0 && physical <= 0x08ff &&
                    ram[physical] == 0x93) {
                    std::fprintf(stderr, "BREAK IOCS pc=%04X ram=%04X value=93 ms=%u\n",
                        instruction, physical, SDL_GetTicks());
                }
#endif
                if (!first_sector_verified && floppy.bytes_read != 0 &&
                    floppy.bytes_read == floppy.sector_size) {
                    if (floppy.matches_ram(ram, physical)) {
                        std::printf("IPL stored %u verified bytes in RAM %04X-%04X\n",
                            floppy.bytes_read, address + 1 - floppy.bytes_read, address);
                        first_sector_verified = true;
                        if (!continue_boot) return save_text() ? 0 : 1;
                    }
#ifndef MZ2500_SDL
                    else {
                        std::fputs("IPL sector transfer differs from D88 data\n", stderr);
                        return 1;
                    }
#endif
                }
            }
        } else if ((pins & Z80_IORQ) && (pins & (Z80_RD | Z80_WR))) {
            const auto port = address & 255;
            const bool write = pins & Z80_WR;
#ifdef MZ2500_SDL
            debugger.observe_io(write, address);
#endif
#if defined(MZ2500_SDL) && !defined(_WIN32) && !defined(__EMSCRIPTEN__)
            if(local_serial.handles(port)){if(write)local_serial.write(port,Z80_GET_DATA(pins),tick);else Z80_SET_DATA(pins,local_serial.read(port,tick));continue;}
#endif
            if (port == 0xc8 || port == 0xc9) audio.advance(tick);
            unsigned value = Z80_GET_DATA(pins);
#ifdef __EMSCRIPTEN__
            if (web_serial.handles(port)) {
                if (write) web_serial.write(port, value, tick);
                else Z80_SET_DATA(pins, web_serial.read(port, tick));
                continue;
            }
#endif
#if defined(MZ2500_SDL) && defined(_WIN32)
            if (serial->handles(port)) {
                if (write) serial->write(port, value, tick);
                else Z80_SET_DATA(pins, serial->read(port, tick));
                continue;
            }
#endif
#ifdef MZ2500_SDL_PICO
            if (pico.handles(port)) {
                pico_used = true;
                const auto port_us = pico_base_us + (tick - pico_base_tick) / (BootAudio::cpu_hz / 1000000);
                pico_last_us = port_us;
                if (write) pico.write(port, value, port_us);
                else Z80_SET_DATA(pins, pico.read(port, port_us));
                continue;
            }
#endif
#ifdef MZ2500_SDL
            if (write && !initial_boot && frame_clock < blank_start &&
                ((port == 0xbd && graphics.register_affects_display(value)) ||
                 (port == 0xf5 && text_changes_display(text_register)) ||
                 port == 0xae || port == 0xf6 || port == 0xf7 ||
                 (port == 0xe8 && ((pio_port_a ^ value) & 0x20)) ||
                 (port == 0xc9 && ym_register == 0x0e))) {
                flush_scanout(frame_clock, tick);
            }
            if (write && port == 0xc8) ym_register = value;
#endif
            if (!write) {
                value = 0xff;
                if (port == 0xb5) value = map[bank];
                if (port >= 0xe4 && port <= 0xe6) value = pit.read(port, tick);
                if (port == 0xc8 || port == 0xc9) value = audio.read(port & 1);
                if (port == 0xbd) {
                    // Approximate the two status edges polled by the boot loader.
                    value = ((tick / 512) % 2) * 0x80 | ((tick / 128) % 2);
                }
                if (port == 0xca) value = 0x30;
#ifdef MZ2500_SDL
                if (port == 0xcc) value = rtc.read(address, tick);
                if (!initial_boot && port >= 0xbc && port <= 0xbf) value = graphics.read_port(port, timing.graphics_vblank);
                if (port == 0xad) value = emm.read(address);
                if (!sasi_rom.empty()) {
                    if (port == 0xa4 || port == 0xa5) value = sasi.read(port);
                    if (port == 0xa9 && sasi_rom_page < 128) {
                        value = sasi_rom[sasi_rom_page * 256 + (address >> 8)];
                    }
                }
#endif
                if (port == 0xe2) value = ppi_port_c;
                if (port == 0xe8) value = pio_port_a;
                if (port == 0xef) {
#ifdef MZ2500_SDL
                    const auto buttons = joystick_buttons((joystick_select >> 6) & 1);
#else
                    constexpr unsigned buttons = 0;
#endif
                    value = mz_joystick_port(joystick_select, buttons);
#ifdef MZ2500_SDL
                    if (trace_joystick) {
                        const unsigned joy = (joystick_select >> 6) & 1;
                        const unsigned sample = (buttons << 16) | (joystick_select << 8) | value;
                        if (sample != previous_joystick_sample[joy]) {
                            previous_joystick_sample[joy] = sample;
                            char line[128];
                            std::snprintf(line, sizeof(line), "JOY%u tick=%llu PC=%04X SEL=%02X IN=%02X EF=%02X",
                                joy + 1, static_cast<unsigned long long>(tick), instruction,
                                joystick_select, buttons, unsigned(value));
#ifdef __EMSCRIPTEN__
                            web_joystick_trace(line);
#else
                            std::fprintf(stderr, "%s\n", line);
#endif
                        }
                    }
#endif
#if defined(__EMSCRIPTEN__) && defined(MZ2500_SDL)
                    const unsigned shift = ((joystick_select >> 6) & 1) * 4;
                    const auto idle = mz_joystick_port(joystick_select, 0);
                    const unsigned pressed = idle & ~value;
                    joystick_reads |= (1u | ((pressed & 0x20) ? 2u : 0u) |
                        ((pressed & 0x10) ? 4u : 0u)) << shift;
#endif
                }
#ifdef MZ2500_SDL
                if (port == 0xea) {
                    value = terminal.keyboard_port(pio_port_a);
                    if (boot_keys.active()) {
                        const auto page = map[instruction >> 13];
                        value = boot_keys.read(pio_port_a, value, terminal.held_boot_keys(),
                            page >= 0x34 && page < 0x38, tick);
                    }
                }
                if (port == 0xe1) {
                    if (cassette.moving()) audio.advance(tick);
                    const auto cmt_status = cassette.status(tick);
                    if (trace_cmt) {
                        // READ changes at audio frequency during playback. Log it only during search.
                        const auto status = cmt_status & (cassette.playing() ? 0x38 : 0x78);
                        if (status != previous_cmt_status) {
                            log_cmt("IN E1", cmt_status);
                            previous_cmt_status = status;
                        }
                    }
                    // MZ-2500 hardware measurements show horizontal-period transitions on E1h bit 0.
                    const bool display_status = active_boot_mode == 0
                        ? timing.graphics_hblank(frame_clock) : !timing.graphics_vblank;
                    value = 0x06 | cmt_status |
                        display_status | (terminal.keyboard_port(pio_port_a) & 0x80);
                }
                if (terminal.tracing_break() && (port == 0xea || port == 0xe1) &&
                    !(value & 0x80) && (break_reads++ < 32 || break_reads % 256 == 0)) {
                    std::fprintf(stderr, "BREAK I/O pc=%04X port=%02X column=%02X value=%02X ms=%u\n",
                        instruction, port, pio_port_a, value, SDL_GetTicks());
                }
#else
                if (port == 0xea && pio_port_a == 0x40) value = 0xfb;
                if (port == 0xf4) {
                    // Probe-only display timing to let IPL see both status edges.
                    value = !vertical_blank | ((tick / 128) % 2) * 2;
                }
#endif
#ifdef MZ2500_SDL
                if (port >= 0xf4 && port <= 0xf7) {
                    value = !timing.text_vblank | (!timing.text_hblank(frame_clock) ? 2 : 0);
                }
#endif
                if (port >= 0xd8 && port <= 0xdb) value = floppy.read(port, tick);
            }
            const auto count = accesses[write][port]++;
            if (count < 12 || (trace_fdc && port >= 0xd8 && port <= 0xde && count < 1000)) {
                std::printf("%8llu PC=%04X %s %04X %02X\n", static_cast<unsigned long long>(tick), instruction,
                    write ? "OUT" : " IN", address, value);
            }
            if (!write) {
                Z80_SET_DATA(pins, value);
                if (port == 0xb5) {
                    bank = (bank + 1) & 7;
                }
#ifdef MZ2500_SDL
            } else if (!sasi_rom.empty() && (port == 0xa4 || port == 0xa5)) {
                sasi.write(port, value);
#ifdef __EMSCRIPTEN__
                if (port == 0xa4 && !sasi.transfer_active()) hashed_disks.fill({});
#endif
            } else if (port == 0xa8) {
                sasi_rom_page = value;
            } else if (port == 0xac) {
                emm.select(address, value);
            } else if (port == 0xad) {
                emm.write(address, value);
#endif
            } else if (port >= 0xd8 && port <= 0xde) {
#ifdef MZ2500_SDL
                if (port == 0xdc) fd_drive = (value & 3) ^ (audio.floppy_reversed() ? 2 : 0);
                else
#endif
                    floppy.write(port, value, tick);
            } else if (port == 0xc8 || port == 0xc9) {
                audio.write(port & 1, value);
            } else if (port >= 0xe4 && port <= 0xe7) {
                pit.write(port, value, tick);
            } else if (port == 0xc6) {
                interrupts.select(value);
            } else if (port == 0xc7) {
                interrupts.set_vector(value);
#ifdef MZ2500_SDL
            } else if (port == 0xcc) {
                rtc.write(address, value, tick);
            } else if (port == 0xae) {
                graphics.write_expanded_palette(address, value);
            } else if (port == 0xbc) {
                graphics.select(value);
            } else if (port == 0xbd) {
                graphics.write_register(value);
            } else if (memory_mode == 2 && port >= 0xf4 && port <= 0xf7) {
                compatibility_bank = value & 7;
            } else if (memory_mode == 3 && port >= 0xf4 && port <= 0xf7) {
                switch (port) {
                case 0xf4: compatibility_background = value & 7; break;
                case 0xf5: compatibility_foreground = value & 15; break;
                case 0xf6: compatibility_mask = value & 7; break;
                case 0xf7: compatibility_bank = value & 3; break;
                }
            } else if (port == 0xf6) {
                graphics.set_plane_mask(value);
            } else if (port == 0xf5 && text_register >= 0x80 && text_register < 0x90) {
                graphics.set_palette(text_register & 15, value);
            } else if (port == 0xf5 && text_register == 0x0a) {
                graphics.set_color_control(value);
            } else if (port == 0xf5 && text_register == 0x0b) {
                graphics.set_border_low(value);
            } else if (port == 0xf5 && text_register == 0x0c) {
                graphics.set_border_high(value);
            } else if (port == 0xce) {
                dictionary_bank = value & 0x1f;
            } else if (port == 0xcf) {
                kanji_bank = value;
            } else if (port == 0xf5 && text_register == 0) {
                text_mode = value;
                graphics.set_g16((value & 1) != 0);
            } else if (port == 0xf5 && text_register == 3) {
                text_top = value * (crt_15khz ? 1 : 2);
                text_display.start = std::clamp((int(value) - (crt_15khz ? 38 : 17)) * 2, 0, int(text_height));
            } else if (port == 0xf5 && text_register == 5) {
                text_bottom = value * (crt_15khz ? 1 : 2);
                text_display.end = std::clamp((int(value) - (crt_15khz ? 38 : 17)) * 2, 0, int(text_height));
            } else if (port == 0xf5 && text_register == 7) {
                text_left = value & 0x7f;
            } else if (port == 0xf5 && text_register == 8) {
                text_right = value & 0x7f;
            } else if (port == 0xf5 && text_register == 9) {
                // One register step is two scanlines on the 400-line output.
                vertical_scroll = (value & 0x0f) * 2;
            } else if (port == 0xf7) {
                short_font = (value & 1) != 0;
#endif
            } else if (port == 0xf4) {
                text_register = value;
            } else if (port == 0xf5 && text_register == 1) {
                text_origin = (text_origin & 0x700) | value;
            } else if (port == 0xf5 && text_register == 2) {
                text_origin = (text_origin & 0xff) | ((value & 7) << 8);
#ifdef MZ2500_SDL
            } else if (port == 0xe0) {
                audio.advance(tick);
                cassette.write_control(value, tick);
                if (trace_cmt && value != previous_cmt_control) {
                    log_cmt("OUT E0", value);
                    previous_cmt_control = value;
                }
#endif
            } else if (port == 0xe2 || port == 0xe3) {
                const auto previous = ppi_port_c;
                if (port == 0xe2) {
                    ppi_port_c = value;
                } else if (!(value & 0x80)) {
                    const auto bit = 1u << ((value >> 1) & 7);
                    if (value & 1) ppi_port_c |= bit;
                    else ppi_port_c &= ~bit;
                }
                if ((previous ^ ppi_port_c) & 4) audio.set_beeper((ppi_port_c & 4) != 0, tick);
                // A rising edge on 8255 PC1 resets the CPU and switches to RAM.
                if (!(previous & 2) && (ppi_port_c & 2)) {
                    std::puts("8255 PC1: reset CPU into RAM");
                    reset_into_ram();
                }
            } else if (port == 0xe8) {
                pio_port_a = value;
            } else if (port == 0xef) {
                joystick_select = value;
            } else if (port == 0xb7) {
                if (!(memory_mode & 2) && (value & 2)) {
                    map = {0, 1, 2, 3, 4, 5, 6, 7};
                    trace_compat_entry = true;
                    std::printf("Compatibility mode %s: PC=%04X, mapping RAM\n",
                        value & 1 ? "MZ-2000" : "MZ-80B", instruction);
                    print_map(map);
                }
                memory_mode = value & 3;
            } else if (port == 0xb4) {
                bank = value & 7;
            } else if (port == 0xb5) {
                // The MMU block selector connects only the low six data bits.
                map[bank] = value & 0x3f;
                bank = (bank + 1) & 7;
                if (accesses[write][port] <= 12) print_map(map);
            }
        }
#ifdef MZ2500_SDL
        } // CPU slots; peripheral clocks are advanced only by the outer loop.
#endif
    }
    std::printf("clock limit reached at PC=%04X\n", instruction);
    if (continue_boot) save_text();
    return 1;
}








#ifdef MZ2500_SDL
#ifdef _WIN32
static int sdl_main(int argc, char** argv)
#else
int main(int argc, char** argv)
#endif
{
    for (int i=1;i<argc;++i) if (std::string_view(argv[i]) == "--hdd-write") {
        std::fputs("--hdd-write was removed. Use --hdd and the HD menu Write protect setting.\n", stderr);
        return 2;
    }

#ifdef __EMSCRIPTEN__
    struct WebStopNotification {
        ~WebStopNotification() { web_machine_stopped(); }
    } stop_notification;
    const std::filesystem::path settings_path = "/mz2500-sdl.ini";
#else
    int boot_mode_override = -1;
#ifdef _WIN32
    std::string serial_port;
    bool serial_listen = false;
    if (argc == 2 && std::string_view(argv[1]) == "--list-serial-ports") {
        for (const auto& port : WindowsSerial::ports()) std::puts(port.c_str());
        return 0;
    }
#endif
    int remaining_argc = 1;
    for (int i = 1; i < argc; ++i) {
        const std::string_view option(argv[i]);
#ifdef _WIN32
        if (option == "--serial-listen") {
            serial_listen = true;
            continue;
        }
        if (option == "--serial-port") {
            if (i + 1 >= argc || !WindowsSerial::port_name(argv[i + 1]))
                return sdl_startup_error("--serial-port requires a Windows COM name, such as COM3.");
            serial_port = argv[++i];
            continue;
        }
#endif
        if (option != "--boot-mode") {
            argv[remaining_argc++] = argv[i];
            continue;
        }
        if (++i == argc)
            return sdl_startup_error("--boot-mode requires mz2500, mz2000, or mz80b.");
        const std::string_view mode = argv[i];
        if (mode == "mz2500") boot_mode_override = 0;
        else if (mode == "mz2000") boot_mode_override = 1;
        else if (mode == "mz80b") boot_mode_override = 2;
        else return sdl_startup_error("Invalid --boot-mode. Use mz2500, mz2000, or mz80b.");
    }
    argc = remaining_argc;
    argv[argc] = nullptr;
#ifdef _WIN32
    if (serial_listen && !serial_port.empty())
        return sdl_startup_error("Choose either --serial-listen or --serial-port.");
    standalone_windows_launch = argc == 1;
#endif
    auto* base = SDL_GetBasePath();
    if (!base)
        return sdl_startup_error(std::string("Cannot locate the executable directory: ") + SDL_GetError(), 1);
    const auto executable_directory = std::filesystem::u8path(base);
    const auto settings_path = executable_directory / "mz2500-sdl.ini";
    SDL_free(base);
#ifdef _WIN32
    std::array<std::string, 4> default_args;
    std::array<char*, 5> default_argv{};
    if (standalone_windows_launch) {
        const auto roms = executable_directory / "roms";
        const SdlPreferences saved_roms(settings_path);
        const auto startup_rom = [&](const char* key, const char* name) {
            const auto selected = saved_roms.get(key);
            const bool enabled = saved_roms.get(std::string(key) + "_enabled", selected.empty() ? "0" : "1") == "1";
            return enabled ? std::filesystem::u8path(selected) : roms / name;
        };
        const auto ipl = startup_rom("ipl_rom", "IPL.ROM");
        const auto kanji = startup_rom("kanji_rom", "KANJI.ROM");
        std::error_code error;
        if (!std::filesystem::is_regular_file(ipl, error) || !std::filesystem::is_regular_file(kanji, error))
            return sdl_startup_error("ROM file unavailable. Check ipl_rom / kanji_rom in mz2500-sdl.ini, or place IPL.ROM and KANJI.ROM in roms.\n\nIPL: " +
                ipl.u8string() + "\nKANJI: " + kanji.u8string());
        default_args = {argv[0], ipl.u8string(), "", kanji.u8string()};
        for (std::size_t i = 0; i < default_args.size(); ++i) default_argv[i] = default_args[i].data();
        argc = int(default_args.size());
        argv = default_argv.data();
    }
    const auto discover_helper = [&](const wchar_t* variable, const wchar_t* filename) {
        if (GetEnvironmentVariableW(variable, nullptr, 0)) return;
        const auto helper = executable_directory / filename;
        std::error_code error;
        if (std::filesystem::is_regular_file(helper, error))
            SetEnvironmentVariableW(variable, helper.c_str());
    };
    discover_helper(L"MZ2500_FILE_HELPER", L"mz2500_file_host.exe");
    discover_helper(L"MZ2500_MIDI_HELPER", L"mz2500_midi_host.exe");
#endif
#endif
    SdlPreferences preferences(settings_path);
    SdlCassette cassette(BootAudio::cpu_hz);
#ifdef __EMSCRIPTEN__
    preferences.set("cmt", std::filesystem::is_regular_file("/CMT.MZT") ? "/CMT.MZT" :
        std::filesystem::is_regular_file("/CMT.WAV") ? "/CMT.WAV" : "");
    const auto tape = preferences.get("cmt");
    if (!tape.empty() && !cassette.insert(tape.c_str()))
        std::fputs("Selected CMT image is unavailable.\n", stderr);
#else
    for (const auto* key : {"fd1", "fd2", "fd3", "fd4", "cmt"}) preferences.erase(key);
#endif
    SdlLaunch launch;
#ifdef _WIN32
    launch.serial_port = std::move(serial_port);
    launch.start_serial_listening = serial_listen;
#endif
    for (unsigned unit = 0; unit < launch.hdd_readonly.size(); ++unit) {
#ifdef __EMSCRIPTEN__
        launch.hdd_readonly[unit] = !web_hdd_writable(unit);
#else
        launch.hdd_readonly[unit] = preferences.get("hd" + std::to_string(unit + 1) + "_write_protect", "0") != "0";
#endif
    }
    for(unsigned unit=0;unit<launch.fdd_readonly.size();++unit)
        launch.fdd_readonly[unit]=preferences.get("fd"+std::to_string(unit+1)+"_write_protect","1")!="0";
    launch.state_directory = settings_path.parent_path();
#ifdef __EMSCRIPTEN__
    launch.emm_expansion = web_emm_expansion() != 0;
#else
    const auto* emm_setting = std::getenv("MZ2500_EMM_KIB");
    const std::string_view emm_size = emm_setting ? emm_setting : "640";
    if (emm_size != "640" && emm_size != "1024") {
        std::fputs("MZ2500_EMM_KIB must be 640 or 1024\n", stderr);
        return 2;
    }
    launch.emm_expansion = preferences.get("emm_expansion", emm_size == "1024" ? "1" : "0") == "1";
#endif
#ifdef __EMSCRIPTEN__
    launch.boot_mode = std::clamp(web_boot_mode(), 0, 2);
#else
    const auto saved_boot_mode = preferences.get("boot_mode");
    launch.boot_mode = saved_boot_mode == "1" ? 1 : saved_boot_mode == "2" ? 2 : 0;
    if (boot_mode_override >= 0) {
        launch.boot_mode = static_cast<unsigned>(boot_mode_override);
        constexpr std::array names{"MZ-2500", "MZ-2000", "MZ-80B"};
        std::fprintf(stderr, "Boot mode override: %s\n", names[launch.boot_mode]);
    }
#endif
    for (const unsigned clock : {4000000u, 6000000u, 8000000u, 12000000u, 16000000u, 24000000u})
        if (preferences.get("clock") == std::to_string(clock)) launch.clock = clock;
    for (const unsigned speed : {0u, 50u, 100u, 200u, 400u})
        if (preferences.get("speed") == std::to_string(speed)) launch.speed = speed;
#ifdef __EMSCRIPTEN__
    launch.clock = web_initial_clock();
    launch.speed = web_initial_speed();
#endif
#ifdef __EMSCRIPTEN__
    launch.virtual16 = (web_crt_mode() & 2) != 0;
    launch.crt_15khz = (web_crt_mode() & 1) != 0;
    launch.compat_boot_target = unsigned(std::clamp(web_compat_boot_target(), 0, 3));
#else
    launch.virtual16 = preferences.get("crt_16mhz") == "1";
    launch.crt_15khz = preferences.get("crt_15khz") == "1";
    const auto saved_boot_target = preferences.get("compat_boot_target", "0");
    if (saved_boot_target.size() == 1 && saved_boot_target[0] >= '0' && saved_boot_target[0] <= '3')
        launch.compat_boot_target = unsigned(saved_boot_target[0] - '0');
#endif
    launch.joystick_enabled = preferences.get("joystick") != "0";
    for (unsigned player = 0; player < launch.joystick_devices.size(); ++player)
        launch.joystick_devices[player] = preferences.get("joy" + std::to_string(player + 1), "auto");
    const auto restore_media = [&](const std::string& key, std::filesystem::path& media) {
        const auto saved = preferences.get(key, "\n");
        if (saved == "\n") return false;
        std::error_code error;
        const auto path = std::filesystem::u8path(saved);
        if (!path.empty() && !std::filesystem::is_regular_file(path, error)) {
            std::fprintf(stderr, "Saved %s image is unavailable; keeping the startup default.\n", key.c_str());
            return false;
        }
        media = path;
        return true;
    };
    if (argc >= 5 && std::string_view(argv[argc - 2]) == "--fd2") {
        launch.floppy[1] = std::filesystem::u8path(argv[argc - 1]);
        argc -= 2;
    }
    if (argc >= 3) launch.floppy[0] = std::filesystem::u8path(argv[2]);
    if (argc >= 7) launch.hdd[0] = std::filesystem::u8path(argv[5]);
#ifndef __EMSCRIPTEN__
    // Mounts share the same per-drive protection setting.
    if (argc < 7 || std::getenv("MZ2500_DEFAULT_HD1")) restore_media("hd1", launch.hdd[0]);
    restore_media("hd2", launch.hdd[1]);
#endif
#ifdef MZ2500_SDL_PICO
#ifdef __EMSCRIPTEN__
    launch.host_enabled = web_pico_enabled(0);
    launch.midi_enabled = web_pico_enabled(1);
#else
    using mzpico::midi_host::environment;
    launch.host = environment("MZ2500_HOST_ROOT");

    launch.host_enabled = preferences.get("pico_file") != "0";
    const auto midi_override = environment("MZ2500_ENABLE_MIDI");
    launch.midi_enabled = (midi_override.empty() ? preferences.get("pico_midi") : midi_override) == "1";
#endif
#endif
    if (argc < 4) {
        std::fputs("usage: mz2500_sdl IPL.ROM boot.D88 KANJI.ROM [--hdd image.HDD SASI.ROM] [--no-mz1r27] [--boot-mode mz2500|mz2000|mz80b]\n", stderr);
        return 2;
    }
    const auto kanji_path = std::filesystem::u8path(argv[3]);
    auto font = load(kanji_path);
    if (font.size() < kanji_rom_size)
        return sdl_startup_error("Expected a 256 KiB KANJI ROM.\n" + kanji_path.u8string());
    auto dictionary_path = settings_path.parent_path() / "DICT.ROM";
#ifndef __EMSCRIPTEN__
    const auto dictionary_next_to_ipl = std::filesystem::u8path(argv[1]).parent_path() / "DICT.ROM";
    if (std::filesystem::is_regular_file(dictionary_next_to_ipl))
        dictionary_path = dictionary_next_to_ipl;
#endif
    std::vector<std::uint8_t> dictionary;
    if (std::filesystem::is_regular_file(dictionary_path)) {
        dictionary = load(dictionary_path);
        if (dictionary.size() != 256 * 1024)
            return sdl_startup_error("Expected a 256 KiB DICT.ROM.\n" + dictionary_path.u8string());
    }
    SdlTerminal terminal(font.data());
#ifndef __EMSCRIPTEN__
    for (unsigned i = 0; i < 2; ++i) {
        const std::string key = i ? "kanji_rom" : "ipl_rom";
        terminal.rom_override_paths[i] = preferences.get(key);
        terminal.rom_override_enabled[i] = preferences.get(key + "_enabled", terminal.rom_override_paths[i].empty() ? "0" : "1") == "1";
    }
#endif
    terminal.hdd_write_protected = launch.hdd_readonly;
    terminal.fdd_write_protected = launch.fdd_readonly;
    terminal.disable_m1_wait = preferences.get("disable_m1_wait") == "1";
    terminal.mouse_iocs=preferences.get("mouse_coordinates")!="relative";
#ifdef __EMSCRIPTEN__
    terminal.mouse_iocs=EM_ASM_INT({return Module.mouseCoordinatePreference?.()==='relative'?0:1;})!=0;
#endif
    const auto read_volume = [&](const char* key) {
        const auto saved = preferences.get(key);
        unsigned level = 0;
        const auto end = saved.data() + saved.size();
        const auto result = std::from_chars(saved.data(), end, level);
        return result.ec == std::errc{} && result.ptr == end && level <= 100 ? level : 100u;
    };
    terminal.sound_volume = read_volume("sound_volume");
#ifndef __EMSCRIPTEN__
    terminal.tape_volume = read_volume("tape_volume");
#endif
    const auto tape_audio = preferences.get("tape_audio", preferences.get("monitor_tape_left") == "1" ? "1" : "0");
    terminal.tape_audio = tape_audio == "2" ? SdlTapeAudio::Muted
        : tape_audio == "1" ? SdlTapeAudio::Stereo : SdlTapeAudio::Right;
    terminal.compatibility_tape_audio = preferences.get("compatibility_tape_audio") == "1";
    terminal.joystick_preferences() = launch.joystick_devices;
    if (!terminal.open())
        return sdl_startup_error(std::string("Cannot open the emulator window: ") + SDL_GetError(), 1);
#ifndef __EMSCRIPTEN__
    terminal.restore_window_scale(preferences.get("window_scale_percent"));
#endif
    int result;
#ifndef __EMSCRIPTEN__
    std::string selected_ipl = argv[1], selected_kanji = argv[3];
#endif
    do {
        result = run_emulator(argc, argv, launch, preferences, cassette, terminal, font, dictionary);
        if (!preferences.save())
            std::fputs("Could not save mz2500-sdl.ini next to the executable.\n", stderr);
#ifndef __EMSCRIPTEN__
        if (result == sdl_restart) {
            // Only menu changes replace active ROMs; command-line overrides survive ordinary resets.
            if (launch.rom_settings_pending[0]) {
                selected_ipl = terminal.rom_override_enabled[0] ? preferences.get("ipl_rom") : (executable_directory / "roms/IPL.ROM").u8string();
                if (load(std::filesystem::u8path(selected_ipl)).size() != 32768)
                    return sdl_startup_error("Selected IPL ROM is unavailable or has a different size.");
                argv[1] = selected_ipl.data();
            }
            if (launch.rom_settings_pending[1]) {
                selected_kanji = terminal.rom_override_enabled[1] ? preferences.get("kanji_rom") : (executable_directory / "roms/KANJI.ROM").u8string();
                const auto replacement = load(std::filesystem::u8path(selected_kanji));
                if (replacement.size() != 262144) return sdl_startup_error("Selected KANJI ROM is unavailable or has a different size.");
                // Keep the backing allocation stable: SdlTerminal holds its data pointer.
                std::copy(replacement.begin(), replacement.end(), font.begin());
                argv[3] = selected_kanji.data();
            }
            launch.rom_settings_pending = {};
        }
#endif
    } while (result == sdl_restart);
    return result;
}
#ifdef _WIN32
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
    int argc = 0;
    auto* arguments = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!arguments) {
        standalone_windows_launch = true;
        return sdl_startup_error("Cannot read the Windows command line.", 1);
    }
    std::vector<std::string> utf8_args;
    utf8_args.reserve(argc);
    for (int i = 0; i < argc; ++i) utf8_args.push_back(std::filesystem::path(arguments[i]).u8string());
    LocalFree(arguments);

    std::vector<char*> argv;
    argv.reserve(utf8_args.size() + 1);
    for (auto& arg : utf8_args) argv.push_back(arg.data());
    argv.push_back(nullptr);
    standalone_windows_launch = argc == 1;
    return sdl_main(argc, argv.data());
}
#endif
#endif
