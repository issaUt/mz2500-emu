#pragma once
#include <functional>
#include "sdl/text_feed.h"
#include <fstream>
#include "core/execution_rate.h"
#include "sdl/iocs_mouse.h"
#include "sdl/slash_ime.h"
#include "sdl/mouse_input_session.h"
#include "sdl/sdl_joystick.h"
#include "sdl/sdl_menu_font.h"
#include "video/text_frame.h"
#include "video/graphics_frame.h"
#include <SDL.h>
#ifndef __EMSCRIPTEN__
#include "sdl/window_size.h"
#endif
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#ifdef _WIN32
#include <SDL_system.h>
#include <SDL_syswm.h>
#include <windows.h>
#include "windows/com0com_listener.h"
#include <commdlg.h>
#include <imm.h>
#include <ime.h>
#endif

enum class SdlMenu { None, File, FD1, FD2, FD3, FD4, HD1, HD2, Cmt, Ext, Option, Help };
enum class SdlSetting { HardDisk, EjectHardDisk, ToggleHddProtection, ToggleFddProtection, ToggleHost, ToggleMidi, IplReset, Reset,
    InsertTape, PlayTape, StopTape, RewindTape, FastForwardTape, EjectTape, NextTapeMarker, PreviousTapeMarker, BootMode, ToggleEmmExpansion, InitializeEmm, SaveState, LoadState, Debugger, New2D, New2DD, ConnectSerial, DisconnectSerial, ListenSerial, SelectIplRom, SelectKanjiRom, ToggleIplRom, ToggleKanjiRom, CrtMode, CompatBootDefault, CompatBootOnce };

enum class SdlTapeAudio { Right, Stereo, Muted };

struct RasterText {
    const std::uint8_t* text;
    const std::uint8_t* pcg;
    unsigned origin, columns, vertical_scroll, mode;
    TextDisplayWindow display;
    bool short_font, blink, expanded_palette;
    unsigned compatibility_mode;
    unsigned compatibility_graphics_mask, compatibility_foreground, compatibility_background;
};

class SdlTerminal {
public:
    std::string loaded_ipl_revision;
    std::string loaded_font_revision;
    void set_font_revision(std::string revision) {
        loaded_font_revision = std::move(revision);
#ifdef __EMSCRIPTEN__
        EM_ASM({Module.fontRevision?.(UTF8ToString($0));}, loaded_font_revision.c_str());
#endif
    }
    bool crt_15khz = false;
    bool virtual16 = false, requested_virtual16 = false;
    bool requested_crt_15khz = false;
    unsigned compat_boot_target = 0;
    bool compat_boot_available = false, compat_boot_restart_pending = false;
    std::array<bool, 2> rom_override_enabled{};
    std::array<std::string, 2> rom_override_paths;
    void set_ipl_revision(std::string revision) {
        loaded_ipl_revision = std::move(revision);
#ifdef __EMSCRIPTEN__
        EM_ASM({Module.iplRevision?.(UTF8ToString($0));}, loaded_ipl_revision.c_str());
#endif
        refresh_window_title();
    }
    SlashIme slash_ime;
    SlashDrive share_drive = SlashDrive::Unknown;
    void update_share_drive(SlashDrive drive) {
        if (share_drive == drive) return;
        share_drive = drive;
#ifdef __EMSCRIPTEN__
        EM_ASM({Module.shareDrive($0);}, int(drive));
#endif
    }
    TextFeed feed;
    void advance_feed() {
#ifdef __EMSCRIPTEN__
        const int request = EM_ASM_INT({return Module.feedRequest();});
        if (request < 0) feed.cancel();
        if (request > 0) {
            std::string data(request, ' ');
            EM_ASM({Module.feedRead(HEAPU8, $0);}, data.data());
            feed.slow = EM_ASM_INT({return Module.feedSlow();});
            if (const char* error = feed.start(data)) EM_ASM({Module.feedError(UTF8ToString($0));}, error);
        }
#endif
        const auto before = feed.position();
        const bool active = feed.active();
        feed.frame((keyboard.read(0x1b) & 0x15) != 0x15);
#ifdef __EMSCRIPTEN__
        if (request || before != feed.position() || active != feed.active())
            EM_ASM({Module.feedProgress($0,$1);}, feed.position(), feed.size());
#else
        if (active != feed.active() || (before != feed.position() && before % 8 == 0)) refresh_window_title();
#endif
    }
    explicit SdlTerminal(const std::uint8_t* font) : font(font) {}
    ~SdlTerminal() {
        joysticks.close();
        if (audio_device) SDL_CloseAudioDevice(audio_device);
        if (audio_stream) SDL_FreeAudioStream(audio_stream);
        SDL_DestroyTexture(texture);
        SDL_DestroyRenderer(renderer);
#ifdef _WIN32
        if(window && slash_ime.enabled)SDL_SetWindowsMessageHook(nullptr,nullptr);
#endif
        SDL_DestroyWindow(window);
        SDL_Quit();
    }
    bool open() {
#ifdef _WIN32
        if(!slash_ime.enabled) ImmDisableIME(static_cast<DWORD>(-1));
        else {
            SDL_SetHint("SDL_IME_SHOW_UI","1");
            SDL_SetHint("SDL_IME_INTERNAL_EDITING","0");
            SDL_SetHint("SDL_IME_SUPPORT_EXTENDED_TEXT","1");
        }
#endif
#ifdef __EMSCRIPTEN__
        web_profile = EM_ASM_INT({return Module.profileEnabled ? 1 : 0;}) != 0;
#endif
        SDL_SetMainReady();
        if (SDL_Init(SDL_INIT_VIDEO) < 0) return false;
        joysticks.initialize(SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) == 0);
        const std::string_view driver = SDL_GetCurrentVideoDriver();
        if (std::getenv("WSL_DISTRO_NAME") && (driver == "wayland" || driver == "x11")) {
            keyboard.enable_wslg_workarounds(driver == "wayland");
        }
#ifdef __EMSCRIPTEN__
        constexpr auto title = "MZ-2500 Web";
#elif defined(MZ2500_CORE_VERSION)
        constexpr auto title = "MZ-2500 SDL - Core v" MZ2500_CORE_VERSION;
#else
        constexpr auto title = "MZ-2500 SDL";
#endif
#ifdef __EMSCRIPTEN__
        // Let CSS scale the view while retaining the logical pixel grid for captures.
        constexpr Uint32 window_flags = 0;
#else
        constexpr Uint32 window_flags = SDL_WINDOW_RESIZABLE;
#endif
        window = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
            text_width, text_height + menu_height + status_height, window_flags);
        if (!window) return false;
#ifdef _WIN32
        if(slash_ime.enabled)SDL_SetWindowsMessageHook(trace_raw_kana,this);
        if (std::getenv("MZ2500_TRACE_RAW_KANA")) {
            SDL_SysWMinfo info{};
            SDL_VERSION(&info.version);
            if (SDL_GetWindowWMInfo(window, &info)) {
                RAWINPUTDEVICE device{1, 6, 0, info.info.win.window};
                if (RegisterRawInputDevices(&device, 1, sizeof(device))) {
                    SDL_SetWindowsMessageHook(trace_raw_kana, this);
                    std::fputs("KANA RAW ready\n", stderr);
                }
            }
        }
#endif
#ifdef __EMSCRIPTEN__
        renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
#else
        renderer = SDL_CreateRenderer(window, -1, 0);
#endif
        if (!renderer || SDL_RenderSetLogicalSize(renderer, text_width, text_height + menu_height + status_height) < 0) return false;
        texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB24,
            SDL_TEXTUREACCESS_STREAMING, text_width, text_height);
        SDL_StopTextInput();
        next_frame = SDL_GetPerformanceCounter();
        reset_execution_rate();
        return texture != nullptr;
    }
    bool open_audio(unsigned source_rate)
    {
        if (audio_stream) return true;
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) return false;
        SDL_AudioSpec requested{};
        requested.freq = 48000;
        requested.format = AUDIO_S16SYS;
        requested.channels = 2;
        requested.samples = 1024;
        SDL_AudioSpec obtained{};
        audio_device = SDL_OpenAudioDevice(nullptr, 0, &requested, &obtained,
            SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
        if (!audio_device) return false;
        audio_stream = SDL_NewAudioStream(AUDIO_S16SYS, 2, source_rate,
            obtained.format, obtained.channels, obtained.freq);
        if (!audio_stream) {
            SDL_CloseAudioDevice(audio_device);
            audio_device = 0;
            return false;
        }
        audio_bytes_per_second = obtained.freq * obtained.channels * sizeof(std::int16_t);
        return true;
    }
    void debugger_pause_audio() { clear_audio(); reset_execution_rate(); }
#ifndef __EMSCRIPTEN__
    bool debugger_present(const RasterText& text, const GraphicsFrame& graphics)
    {
        // Render the stopped machine without changing the in-progress raster.
        paint_rows(raster_scratch.data(), text, graphics, 0, text_height);
        return present_frame(raster_scratch.data());
    }
#endif
    void debug_compatibility_screen(std::uint8_t* pixels, RasterText text,
        const GraphicsFrame& graphics, bool show_text)
    {
        if (show_text) text.compatibility_graphics_mask = 0;
        else text.text = nullptr;
        paint_rows(pixels, text, graphics, 0, text_height);
    }
    static unsigned debug_text_pages(const RasterText& text)
    {
        const auto mode = text.mode & 0x0c;
        return !(text.compatibility_mode & 2) && text.columns == 40 && (mode == 0 || mode == 0x0c) ? 2 : 1;
    }
    void debug_render_text(std::uint8_t* pixels, const RasterText& text, const GraphicsFrame& graphics, unsigned page)
    {
        if (text.compatibility_mode & 2) {
            debug_compatibility_screen(pixels, text, graphics, true);
            return;
        }
        const bool inspect_page = debug_text_pages(text) == 2 && page != 0;
        const unsigned origin = text.origin + (inspect_page ? (page - 1) * 0x400 : 0);
        const bool expanded = graphics.uses_expanded_palette(text.expanded_palette);
        const auto palette = expanded ? graphics.expanded_text_palette() : TextPalette{};
        render_text(text.text, font, pixels, origin, text.pcg, text.short_font, text.columns,
            text.vertical_scroll, (text.mode & 0x10) != 0, text.display,
            inspect_page ? 4 : text.mode, text.blink, false, nullptr, expanded ? &palette : nullptr);
        apply_crt_scanlines(pixels, crt_15khz);
    }
    void reset_machine_output()
    {
        clear_audio();
        next_frame = SDL_GetPerformanceCounter();
        reset_execution_rate();
        raster_x = raster_y = 0;
        disk_activity.fill(false);
        emm_active = false;
        set_cmt_status(false, "No tape", 0, 0);
    }
    bool queue_audio(const std::vector<std::int16_t>& samples)
    {
        if (samples.empty()) return true;
        if (SDL_AudioStreamPut(audio_stream, samples.data(),
                static_cast<int>(samples.size() * sizeof(samples[0]))) < 0) return false;
        // Bound latency if the output device stops draining the queue.
        if (SDL_GetQueuedAudioSize(audio_device) > audio_bytes_per_second * max_audio_queue_ms / 1000) {
            SDL_PauseAudioDevice(audio_device, 1);
            SDL_ClearQueuedAudio(audio_device);
        }
        while (true) {
            const auto size = SDL_AudioStreamGet(audio_stream, audio_buffer.data(),
                static_cast<int>(audio_buffer.size() * sizeof(audio_buffer[0])));
            if (size < 0) return false;
            if (!size) break;
            if (SDL_QueueAudio(audio_device, audio_buffer.data(), size) < 0) return false;
        }
        if (SDL_GetQueuedAudioSize(audio_device) >= audio_bytes_per_second * audio_prebuffer_ms / 1000 &&
            SDL_GetAudioDeviceStatus(audio_device) == SDL_AUDIO_PAUSED) {
            SDL_PauseAudioDevice(audio_device, 0);
        }
        return true;
    }
    bool mouse_iocs=true;
    IocsMouseSnapshot mouse_snapshot;
    MouseInputSession mouse_session;unsigned mouse_generation=0;
    bool synchronize_mouse_session(){
#ifdef __EMSCRIPTEN__
        const auto generation=unsigned(EM_ASM_INT({return Module.mouseInputGeneration?.()??0;}));
#else
        const auto generation=mouse_generation;
#endif
        const bool changed=mouse_session.update(generation,mouse_captured(),mouse_iocs&&mouse_snapshot.valid);
        if(changed)mouse_move_pending=mouse_position_ready=false;
        return changed;
    }
    bool mouse_position_ready=false,mouse_move_pending=false;int mouse_move_from_x=0,mouse_move_from_y=0;
    void update_mouse_snapshot(const IocsMouseSnapshot& value) {
        mouse_snapshot=value;
#ifdef __EMSCRIPTEN__
        EM_ASM({Module.mouseCoordinates?.({mode:$0?'iocs':'relative',valid:!!$1,x:$2,y:$3,minX:$4,minY:$5,maxX:$6,maxY:$7,width:$8,height:$9,visible:!!$10});},int(mouse_iocs),int(value.valid),value.x,value.y,value.min_x,value.min_y,value.max_x,value.max_y,value.screen_width,value.screen_height,int(value.visible));
#endif
    }
    bool absolute_mouse_correction(int& dx,int& dy) {
        mouse_position_ready=false;
        if(!mouse_iocs || !mouse_captured()){mouse_move_pending=false;return false;}
        if(!mouse_snapshot.valid){mouse_move_pending=false;return false;}
        int x,y;
#ifdef __EMSCRIPTEN__
        x=EM_ASM_INT({return Module.mouseTarget?.(0)??-1;});
        y=EM_ASM_INT({return Module.mouseTarget?.(1)??-1;});
#else
        x=mouse_target_x;y=mouse_target_y;
#endif
        if(x<0||y<0){dx=dy=0;mouse_move_pending=false;mouse_position_ready=true;return true;}
        if(mouse_move_pending && mouse_snapshot.x==mouse_move_from_x && mouse_snapshot.y==mouse_move_from_y){dx=dy=0;return true;}
        mouse_move_pending=false;
        const auto delta=mouse_snapshot.correction(x*mouse_snapshot.screen_width/640,y*mouse_snapshot.screen_height/400);dx=delta[0];dy=delta[1];
        mouse_position_ready=dx==0&&dy==0;
        if(mouse_position_ready){
#ifdef __EMSCRIPTEN__
            EM_ASM({Module.mouseTargetComplete?.();});
#else
            mouse_target_x=mouse_target_y=-1;
#endif
        }
        if(!mouse_position_ready){mouse_move_pending=true;mouse_move_from_x=mouse_snapshot.x;mouse_move_from_y=mouse_snapshot.y;}
        return true;
    }
    bool mouse_captured() const {
#ifdef __EMSCRIPTEN__
        return EM_ASM_INT({return Module.mouseCaptured?.()?1:0;})!=0;
#else
        return mouse_capture;
#endif
    }
    bool set_mouse_capture(bool enabled) {
        ++mouse_generation;
        mouse_dx=mouse_dy=0;mouse_buttons=0;mouse_target_x=mouse_target_y=-1;mouse_move_pending=mouse_position_ready=false;
#ifdef __EMSCRIPTEN__
        EM_ASM({Module.setMouseCapture?.(!!$0);},int(enabled));
        return true;
#else
        if(enabled && !(SDL_GetWindowFlags(window)&SDL_WINDOW_INPUT_FOCUS))return false;
        if(SDL_SetRelativeMouseMode(enabled&&!mouse_iocs?SDL_TRUE:SDL_FALSE)!=0)return false;
        SDL_SetWindowGrab(window,enabled?SDL_TRUE:SDL_FALSE);
        SDL_ShowCursor(enabled?SDL_DISABLE:SDL_ENABLE);
        SDL_GetRelativeMouseState(nullptr,nullptr);mouse_capture=enabled;return true;
#endif
    }
    std::array<int,3> take_mouse_input() {
#ifdef __EMSCRIPTEN__
        return {EM_ASM_INT({return Module.takeMouseAxis?.(0)??0;}),EM_ASM_INT({return Module.takeMouseAxis?.(1)??0;}),EM_ASM_INT({return Module.mouseButtons?.()??0;})};
#else
        auto result=std::array<int,3>{mouse_dx,mouse_dy,int(mouse_buttons)};
        mouse_dx=mouse_dy=0;return result;
#endif
    }
    std::uint8_t keyboard_port(unsigned column) const {
#ifdef __EMSCRIPTEN__
        return feed.read(column) & keyboard.read(column) & web_keyboard.read(column);
#else
        return feed.read(column) & keyboard.read(column);
#endif
    }
    unsigned held_boot_keys() const {
        unsigned result = (!(keyboard_port(0x55)&1) ? 1u : 0u) |
            (!(keyboard_port(0x53)&2) ? 2u : 0u) | (!(keyboard_port(0x54)&0x40) ? 4u : 0u);
#ifdef __EMSCRIPTEN__
        return result | unsigned(EM_ASM_INT({return Module.bootHeldKeys?.()??0;}));
#else
        const auto* physical = SDL_GetKeyboardState(nullptr);
        return result | (physical[SDL_SCANCODE_H] ? 1u : 0u) |
            (physical[SDL_SCANCODE_SPACE] ? 2u : 0u) | (physical[SDL_SCANCODE_F] ? 4u : 0u);
#endif
    }
#ifdef __EMSCRIPTEN__
    void begin_web_keyboard_frame() { web_keyboard.begin_frame(); }
    void web_key(int transition) {
        SDL_Event event{};
        event.type = transition > 0 ? SDL_KEYDOWN : SDL_KEYUP;
        event.key.keysym.scancode = static_cast<SDL_Scancode>(transition > 0 ? transition : -transition);
        web_keyboard.handle(event);
    }
#endif
    bool tracing_break() const { return trace_break; }
    bool set_tape_fast_load(bool playing_mzt)
    {
        const bool next = playing_mzt && !realtime_locked;
        if (next != tape_fast_load) {
            tape_fast_load = next;
            next_frame = SDL_GetPerformanceCounter();
        reset_execution_rate();
            clear_audio();
        }
        return tape_fast_load;
    }
    bool realtime() const { return !tape_fast_load && speed_percent == 100; }
    unsigned queued_audio_ms() const
    {
        return audio_bytes_per_second ? SDL_GetQueuedAudioSize(audio_device) * 1000 / audio_bytes_per_second : 0;
    }
    unsigned joystick_buttons(unsigned port) const { return joysticks.buttons(port); }
    bool joystick_enabled() const { return joysticks.enabled; }
    auto& joystick_preferences() { return joysticks.preferences; }
    void set_joystick_enabled(bool enabled) { joysticks.enabled = enabled; }
    void set_emm_activity(bool active) { emm_active = active; }
    void set_disk_activity(unsigned drive, bool active) { disk_activity[drive] = active; }
    void set_timing(unsigned clock, unsigned speed, bool midi)
    {
        z80_hz = clock;
        speed_percent = midi ? 100 : speed;
        realtime_locked = midi;
        reset_execution_rate();
    }
#ifndef __EMSCRIPTEN__
    int window_scale_percent() const { return window_size::halves[window_preset] * 50; }

    void restore_window_scale(const std::string& percent)
    {
        for (int i = 1; i < window_size::fullscreen; ++i)
            if (percent == std::to_string(window_size::halves[i] * 50)) {
                set_window_size(i);
                return;
            }
    }
#endif
    unsigned frame_skip() const { return frame_divisor; }
    void set_frame_skip(unsigned value)
    {
        if (value > 4 || frame_divisor == value) return;
        frame_divisor = value;
        reset_execution_rate();
    }
    unsigned z80_clock() const { return z80_hz; }
    unsigned execution_speed() const { return speed_percent; }
    bool emm_expansion = false;
    std::array<std::string, 10> state_labels;
    std::vector<std::string> state_confirmations;
    bool disable_m1_wait = false;
    bool green_monitor = true;
    bool white_monitor = false;
    bool host_enabled = false, midi_enabled = false;
    std::array<bool, 2> hdd_write_protected{true, true};
    std::array<bool, 4> fdd_write_protected{true,true,true,true};
#ifdef __EMSCRIPTEN__
    std::array<std::string, 4> floppy_names;
#else
    std::array<std::filesystem::path, 4> floppy_paths;
    void set_floppy_path(unsigned drive, const std::filesystem::path& path)
    {
        floppy_paths[drive] = path.empty() ? path : std::filesystem::absolute(path);
    }
    std::array<std::filesystem::path, 2> hdd_paths;
#endif
    void set_cmt_status(bool moving, const char* state, std::uint64_t position_ms, std::uint64_t duration_ms)
    {
        cmt_active = moving;
        cmt_state = state;
        cmt_position_ms = position_ms;
        cmt_duration_ms = duration_ms;
    }
    unsigned boot_mode = 0;
#ifdef _WIN32
    std::string serial_port;
    bool serial_listening = false;
#endif
    void set_applied_boot_mode(unsigned mode)
    {
        applied_boot_mode = mode;
        compatibility_display = 0;
        show_machine_mode(mode);
    }
    static constexpr std::array sound_levels{0u, 25u, 50u, 75u, 100u};
    unsigned sound_volume = 100;
    unsigned tape_volume = 100;
    SdlTapeAudio tape_audio = SdlTapeAudio::Right;
    bool compatibility_tape_audio = false;
    bool uses_compatibility_tape_audio() const { return applied_boot_mode != 0 || compatibility_display != 0; }

    void raster_until(const RasterText& text, const GraphicsFrame& graphics,
        unsigned until_y, unsigned until_x)
    {
        if (frame_phase) return;
        if (until_y < raster_y || (until_y == raster_y && until_x <= raster_x)) return;
        if (!raster_x && !until_x) {
            paint_rows(rgb.data(), text, graphics, raster_y, until_y);
        } else {
            const auto end_y = std::min(text_height, until_y + (until_x ? 1 : 0));
            paint_rows(raster_scratch.data(), text, graphics, raster_y, end_y);
            for (unsigned y = raster_y; y < end_y; ++y) {
                const auto first = y == raster_y ? raster_x : 0;
                const auto end = y < until_y ? text_width : until_x;
                const auto offset = (y * text_width + first) * 3;
                if (end > first) {
                    std::copy_n(raster_scratch.data() + offset, (end - first) * 3, rgb.data() + offset);
                }
            }
        }
        raster_y = until_y;
        raster_x = until_x;
    }

    template<class MountFloppy, class ApplySetting>
    int frame(const RasterText& text, const GraphicsFrame& graphics,
        unsigned frame_clocks, unsigned cpu_hz, MountFloppy mount_floppy, ApplySetting apply_setting,
        const std::function<bool(const SDL_Event&)>& debugger_event = {}) {
        compatibility_display = text.compatibility_mode & 2 ? text.compatibility_mode : 0;
        show_machine_mode(compatibility_display ? (compatibility_display == 3 ? 1 : 2) : applied_boot_mode);
        keyboard.begin_frame();
        advance_feed();
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if(event.type==SDL_WINDOWEVENT && (event.window.event==SDL_WINDOWEVENT_FOCUS_LOST || event.window.event==SDL_WINDOWEVENT_MINIMIZED))set_mouse_capture(false);
            if (close_requested(event)) {set_mouse_capture(false);return 0;}
#if SDL_VERSION_ATLEAST(2,0,22)
            if(event.type==SDL_TEXTEDITING_EXT){
                slash_ime.handle(window,event);
                SDL_free(event.editExt.text);
                continue;
            }
#endif
            if (event.type == SDL_KEYDOWN && event.key.windowID == SDL_GetWindowID(window)) {
                if (feed.active() && event.key.keysym.scancode == SDL_SCANCODE_ESCAPE) {
                    feed.cancel();
                    refresh_window_title();
#ifdef __EMSCRIPTEN__
                    EM_ASM({Module.feedProgress(0,0);});
#endif
                    continue;
                }
            }
            if(slash_ime.handle(window,event)){
                refresh_window_title();
                continue;
            }
#ifndef __EMSCRIPTEN__
            if(event.type==SDL_KEYDOWN && event.key.windowID==SDL_GetWindowID(window) && event.key.keysym.scancode==SDL_SCANCODE_RETURN && (event.key.keysym.mod&KMOD_CTRL)){
                if(!event.key.repeat){mouse_toggle_key=true;set_mouse_capture(!mouse_captured());}continue;
            }
            if(event.type==SDL_KEYUP && event.key.windowID==SDL_GetWindowID(window) && event.key.keysym.scancode==SDL_SCANCODE_RETURN && mouse_toggle_key){mouse_toggle_key=false;continue;}
            if(mouse_captured() && event.type==SDL_MOUSEMOTION){
                if(mouse_iocs){mouse_target_x=std::clamp(event.motion.x,0,639);mouse_target_y=std::clamp(event.motion.y-24,0,399);}mouse_dx=std::clamp(mouse_dx+event.motion.xrel,-32768,32767);mouse_dy=std::clamp(mouse_dy+event.motion.yrel,-32768,32767);continue;}
            if(mouse_captured() && (event.type==SDL_MOUSEBUTTONDOWN || event.type==SDL_MOUSEBUTTONUP)){
                const unsigned bit=event.button.button==SDL_BUTTON_LEFT?1:event.button.button==SDL_BUTTON_RIGHT?2:0;
                if(event.type==SDL_MOUSEBUTTONDOWN)mouse_buttons|=bit;else mouse_buttons&=~bit;continue;
            }
#endif
            if (debugger_event && debugger_event(event)) {set_mouse_capture(false);continue;}
            joysticks.handle(event);
#ifndef __EMSCRIPTEN__
            if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_RIGHT && compat_boot_available) {
                const SDL_Point point{event.button.x,event.button.y};
                if (SDL_PointInRect(&point,&ipl_button)) {
                    if (!settings(SdlMenu::Option,mount_floppy,apply_setting,true)) return 0;
                    return 1;
                }
            }
            if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT) {
                const SDL_Point point{event.button.x, event.button.y};
                const bool ipl_reset = SDL_PointInRect(&point, &ipl_button);
                if (ipl_reset || SDL_PointInRect(&point, &reset_button)) {
                    apply_setting(ipl_reset ? SdlSetting::IplReset : SdlSetting::Reset, 0, nullptr);
                    return 1;
                }
            }
#endif
            if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT &&
                event.button.y >= 0 && event.button.y < menu_height) {
                const auto menu = menu_at(event.button.x);
                if (menu != SdlMenu::None && !settings(menu, mount_floppy, apply_setting)) return 0;
                continue;
            }
            if (event.type == SDL_DROPFILE) {
                if (!mount_floppy(0, event.drop.file)) {
                    std::fputs("FD1: cannot open D88 image\n", stderr);
                }
                SDL_free(event.drop.file);
                next_frame = SDL_GetPerformanceCounter();
        reset_execution_rate();
                continue;
            }
            if ((event.type == SDL_KEYDOWN || event.type == SDL_KEYUP) &&
                event.key.keysym.scancode == SDL_SCANCODE_F12) {
                if (event.type == SDL_KEYUP && menu_key_down) {
                    menu_key_down = false;
                    continue;
                }
                if (event.type == SDL_KEYDOWN && (menu_key_down || (event.key.keysym.mod & KMOD_CTRL))) {
                    if (!event.key.repeat) {
                        menu_key_down = true;
                        if (!settings(SdlMenu::File, mount_floppy, apply_setting)) return 0;
                    }
                    continue;
                }
            }
            if (trace_break && (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP) &&
                (event.key.keysym.sym == SDLK_END || event.key.keysym.sym == SDLK_PAUSE ||
                    event.key.keysym.scancode == SDL_SCANCODE_END ||
                    event.key.keysym.scancode == SDL_SCANCODE_PAUSE)) {
                std::fprintf(stderr, "BREAK SDL %s scan=%d sym=%d repeat=%d ms=%u\n",
                    event.type == SDL_KEYDOWN ? "down" : "up", int(event.key.keysym.scancode),
                    int(event.key.keysym.sym), int(event.key.repeat), SDL_GetTicks());
            }
            keyboard.handle(event);
            if (trace_keyboard && (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP)) {
                const auto& key = event.key;
                std::fprintf(stderr, "KEY %s scan=%d sym=%d repeat=%d time=%u matrix11=%02X\n",
                    key.type == SDL_KEYDOWN ? "down" : "up", int(key.keysym.scancode),
                    int(key.keysym.sym), int(key.repeat), key.timestamp, unsigned(keyboard.read(0x1b)));
            }
            if (trace_algo && (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP)) {
                std::fprintf(stderr, "ALGO SDL %s scan=%d sym=%d repeat=%d mapped=%d matrix=%02X event_ms=%u ms=%u\n",
                    event.type == SDL_KEYDOWN ? "down" : "up", int(event.key.keysym.scancode),
                    int(event.key.keysym.sym), int(event.key.repeat),
                    int(SdlKeyboard::is_algo(event.key.keysym.scancode)), unsigned(keyboard.read(0x1d)),
                    event.key.timestamp, SDL_GetTicks());
            }
        }
        if(slash_ime.pending){
            slash_ime.pending=false;
            if(SDL_GetKeyboardFocus()==window && slash_ime.toggle(window))refresh_window_title();
        }
        joysticks.update((SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0);
        const auto frequency = SDL_GetPerformanceFrequency();
        const auto period = !tape_fast_load && speed_percent ? frequency * frame_clocks * 100 / cpu_hz / speed_percent : 0;
        const auto now = SDL_GetPerformanceCounter();
#ifdef __EMSCRIPTEN__
        if (web_profile && profile_last_return && now >= profile_last_return) {
            profile_core += now - profile_last_return;
            ++profile_frames;
        }
#endif
        if (execution_rate.frame(now, frequency, double(frame_clocks) / cpu_hz,
                tape_fast_load ? 0 : speed_percent)) {
            refresh_window_title();
#ifdef __EMSCRIPTEN__
            if (web_profile && profile_frames) {
                const double scale = 1000.0 / frequency / profile_frames;
                EM_ASM({Module.executionProfile?.($0,$1,$2);}, profile_core * scale, profile_render * scale, profile_yield * scale);
                profile_core = profile_render = profile_yield = profile_frames = 0;
            }
#endif
        }
        next_frame += period;
        // Count emulated frames, not CPU instructions or host event loops.
        const bool draw = frame_phase == 0;
#ifndef __EMSCRIPTEN__
        // Input and guest clocks still advance on every guest frame.
        if (!frame_divisor && !tape_fast_load && speed_percent == 0) {
            if (now < fast_present_deadline) {
                raster_y = raster_x = 0;
                return 1;
            }
            fast_present_deadline = now + frequency / 60;
        } else {
            fast_present_deadline = 0;
        }
#endif
#ifdef __EMSCRIPTEN__
        const bool fast = tape_fast_load || speed_percent == 0 || speed_percent > 100;
        // Catch up guest frames without repeatedly rendering and yielding
        // while the browser is behind. Audio advances on every guest frame.
        const bool overdue = now >= next_frame;
        if (!frame_divisor && overdue && (fast || now - next_frame >= period) && now < web_next_yield) {
            raster_y = raster_x = 0;
            if (web_profile) profile_last_return = SDL_GetPerformanceCounter();
            return 1;
        }
#endif
        if (draw) {
            raster_until(text, graphics, text_height, 0);
            // A 200-line CRT exposes one sampled line, doubled only for the host window.
            apply_crt_scanlines(rgb.data(), crt_15khz);
            if (!present_frame(rgb.data())) return -1;
            execution_rate.presented();
        }
        raster_y = raster_x = 0;
        if (++frame_phase >= frame_divisor) frame_phase = 0;
#ifdef __EMSCRIPTEN__
        // Rendering also consumes the frame's time budget.
        const auto after_render = SDL_GetPerformanceCounter();
        const auto delay = after_render < next_frame
            ? static_cast<Uint32>((next_frame - after_render) * 1000 / frequency) : 0;
        if (!draw && !delay && after_render < web_next_yield) {
            if (web_profile) profile_last_return = after_render;
            return 1;
        }
        emscripten_sleep(delay);
        const auto after_yield = SDL_GetPerformanceCounter();
        if (web_profile) {
            profile_render += after_render - now;
            profile_yield += after_yield - after_render;
            profile_last_return = after_yield;
        }
        web_next_yield = after_yield + frequency / 100;
#else
        if (now < next_frame) SDL_Delay(static_cast<Uint32>((next_frame - now) * 1000 / frequency));
#endif
        // Keep the deadline after a short stall so subsequent frames can
        // restore the audio reserve. Drop the backlog after a long pause.
        if (now >= next_frame && now - next_frame > frequency * max_frame_lag_ms / 1000) next_frame = now;
        return 1;
    }
    static bool wait_event(SDL_Event& event, bool allow_web_reset = false)
    {
#ifdef __EMSCRIPTEN__
        for (;;) {
            if (allow_web_reset && EM_ASM_INT({ return Module.menuResetPending?.() ? 1 : 0; })) return false;
            if (SDL_PollEvent(&event)) return true;
            emscripten_sleep(12);
        }
#else
        (void)allow_web_reset;
        if (!SDL_WaitEvent(&event)) {
            std::fprintf(stderr, "SDL event wait failed: %s. Polling until the next event.\n", SDL_GetError());
            while (!SDL_PollEvent(&event)) SDL_Delay(12);
        }
        return true;
#endif
    }

private:
#ifndef __EMSCRIPTEN__
    int window_preset = 0;
    bool set_window_size(int choice)
    {
        if (!window_size::apply(window, choice, text_width, text_height + menu_height + status_height))
            return false;
        // Remember the requested preset even when the desktop limits the actual size.
        if (choice != window_size::fullscreen) window_preset = choice;
        return true;
    }
#endif
    bool present_frame(const std::uint8_t* pixels)
    {
        const SDL_Rect viewport{0, menu_height, text_width, text_height};
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        if (SDL_UpdateTexture(texture, nullptr, pixels, text_width * 3) < 0 ||
            SDL_RenderClear(renderer) < 0 || SDL_RenderCopy(renderer, texture, nullptr, &viewport) < 0)
            return false;
        draw_menu_bar(SdlMenu::None);
        draw_status_bar();
        SDL_RenderPresent(renderer);
        return true;
    }

    bool close_requested(const SDL_Event& event) const
    {
        return event.type == SDL_QUIT || (event.type == SDL_WINDOWEVENT &&
            event.window.event == SDL_WINDOWEVENT_CLOSE && event.window.windowID == SDL_GetWindowID(window));
    }
    static constexpr int menu_height = 24;
    static constexpr int status_height = 24;
    static constexpr SDL_Rect reset_button{8, menu_height + text_height + 2, 56, 20};
    static constexpr SDL_Rect ipl_button{70, menu_height + text_height + 2, 44, 20};
    unsigned applied_boot_mode = 0;
    void show_machine_mode(unsigned mode)
    {
#ifndef __EMSCRIPTEN__
        if (mode == displayed_machine_mode) return;
        displayed_machine_mode = mode;
        refresh_window_title();
#else
        (void)mode;
#endif
    }
    void reset_execution_rate()
    {
        execution_rate.reset();
        frame_phase = 0;
        fast_present_deadline = 0;
#ifdef __EMSCRIPTEN__
        profile_last_return = profile_core = profile_render = profile_yield = profile_frames = 0;
#endif
        refresh_window_title();
    }
    void refresh_window_title()
    {
#ifndef __EMSCRIPTEN__
        if (!window || displayed_machine_mode > 2) return;
        constexpr std::array names{"MZ-2500", "MZ-2000", "MZ-80B"};
        std::string title = std::string(names[displayed_machine_mode]) + " SDL";
#ifdef MZ2500_CORE_VERSION
        title += " - Core v" MZ2500_CORE_VERSION;
#endif
        if (virtual16) title += " | CRTC 16MHz";
        else if (crt_15khz) title += " | CRT 15kHz";
        char timing[64];
        const unsigned target = tape_fast_load ? 0 : speed_percent;
        if (target) std::snprintf(timing, sizeof(timing), " | CPU %.0fMHz / x%.2g / ", z80_hz / 1000000.0, target / 100.0);
        else std::snprintf(timing, sizeof(timing), " | CPU %.0fMHz / 最高速 / ", z80_hz / 1000000.0);
        if(slash_ime.active) title += slash_ime.rejected ? " [IME: unsupported input]" : " [IME]";
        if (feed.active()) title += " [Text " + std::to_string(feed.position()) + "/" +
            std::to_string(feed.size()) + " Esc: Stop]";
        title += timing;
        title += execution_rate.label(target);
        if (execution_rate.available()) {
            std::snprintf(timing, sizeof(timing), " / %.1f FPS", execution_rate.fps());
            title += timing;
        } else title += " / -- FPS";
        SDL_SetWindowTitle(window, title.c_str());
#else
        EM_ASM({Module.executionRate?.($0, $1, $2, $3);}, z80_hz,
            tape_fast_load ? 0 : speed_percent,
            execution_rate.available() ? execution_rate.multiplier() : -1.0, execution_rate.fps());
#endif
    }
#ifndef __EMSCRIPTEN__
    unsigned displayed_machine_mode = 3;
#endif
    static constexpr std::array tab_edges{0, 84, 137, 190, 243, 296, 349, 402, 464, 522, 584, 640};
    static constexpr int row_height = 24;
    bool cmt_active = false;
    bool emm_active = false;
    const char* cmt_state = "No tape";
    std::uint64_t cmt_position_ms = 0, cmt_duration_ms = 0;

#ifdef _WIN32
    SDL_Texture* ime_strip=nullptr; // owned by the SDL renderer
    std::string ime_displayed;
    int ime_cursor=-1;
    bool ime_positioned=false;
    void draw_ime_preview(int top){
        draw_label(124,top+4,"IME");
        const SDL_Rect area{156,top+1,text_width-162,status_height-2};
        const auto& input=slash_ime.composing;
        if(!ime_strip || ime_displayed!=input || ime_cursor!=slash_ime.caret){
            if(!ime_strip)ime_strip=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGB888,
                SDL_TEXTUREACCESS_STREAMING,area.w,area.h);
            if(!ime_strip)return;
            auto dc=CreateCompatibleDC(nullptr);
            if(!dc)return;
            BITMAPINFO bi{};
            bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth=area.w;
            bi.bmiHeader.biHeight=-area.h;
            bi.bmiHeader.biPlanes=1;
            bi.bmiHeader.biBitCount=32;
            void* pixels=nullptr;
            auto dib=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&pixels,nullptr,0);
            if(!dib){DeleteDC(dc);return;}
            auto old=SelectObject(dc,dib);
            auto face=CreateFontW(-17,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,SHIFTJIS_CHARSET,
                OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Meiryo UI");
            auto prev=face?SelectObject(dc,face):nullptr;
            const int n=MultiByteToWideChar(CP_UTF8,0,input.c_str(),-1,nullptr,0);
            std::wstring str(n,L' ');
            if(n)MultiByteToWideChar(CP_UTF8,0,input.c_str(),-1,str.data(),n);
            const int len=n?n-1:0;
            const int pos=slash_ime.caret<0?len:std::min(len,slash_ime.caret);
            SIZE before{};
            if(pos)GetTextExtentPoint32W(dc,str.data(),pos,&before);
            int x=std::min(6,area.w-8-int(before.cx));
            RECT bounds{0,0,area.w,area.h};
            SetBkColor(dc,RGB(246,249,252));
            SetTextColor(dc,RGB(14,35,60));
            ExtTextOutW(dc,x,1,ETO_OPAQUE|ETO_CLIPPED,&bounds,str.data(),len,nullptr);
            RECT bar{x+before.cx,3,x+before.cx+2,area.h-3};
            SetBkColor(dc,RGB(0,106,165));
            ExtTextOutW(dc,0,0,ETO_OPAQUE,&bar,nullptr,0,nullptr);
            GdiFlush();
            if(SDL_UpdateTexture(ime_strip,nullptr,pixels,area.w*4)==0){
                ime_displayed=input;
                ime_cursor=slash_ime.caret;
            }
            if(prev)SelectObject(dc,prev);
            if(face)DeleteObject(face);
            SelectObject(dc,old);
            DeleteObject(dib);
            DeleteDC(dc);
        }
        SDL_RenderCopy(renderer,ime_strip,nullptr,&area);
        if(!ime_positioned){SDL_SetTextInputRect(&area);ime_positioned=true;}
    }
#endif
    void draw_status_bar()

    {
        constexpr int top = menu_height + text_height;
        const SDL_Rect panel{0, top, text_width, status_height};
        SDL_SetRenderDrawColor(renderer, 34, 45, 57, 255);
        SDL_RenderFillRect(renderer, &panel);
        char label[64]{};
        std::snprintf(label, sizeof(label), "CMT  %s", cmt_state);
        if(mouse_captured()&&!cmt_duration_ms)std::snprintf(label,sizeof(label),"MOUSE Ctrl+Enter");
#ifdef __EMSCRIPTEN__
        draw_label(12, top + 4, label);
#else
        SDL_SetRenderDrawColor(renderer, 50, 80, 97, 255);
        SDL_RenderFillRect(renderer, &ipl_button);
        SDL_RenderFillRect(renderer, &reset_button);
        draw_label(ipl_button.x + 8, top + 4, "IPL");
        draw_label(reset_button.x + 8, top + 4, "RESET");
#ifdef _WIN32
        if(slash_ime.active){draw_ime_preview(top);return;}
        ime_positioned=false;
#endif
        draw_label(126, top + 4, label);
#endif
        if(mouse_captured()) draw_label(568,top+4,"M");
        const auto current = static_cast<unsigned>(cmt_position_ms / 1000);
        const auto duration = static_cast<unsigned>(cmt_duration_ms / 1000);
        if (cmt_duration_ms) {
            std::snprintf(label, sizeof(label), "%02u:%02u / %02u:%02u",
                current / 60, current % 60, duration / 60, duration % 60);
#ifdef __EMSCRIPTEN__
            const SDL_Rect track{342, top + 9, 218, 6};
#else
            const SDL_Rect track{388, top + 9, 172, 6};
#endif
            // The digits, spaces and separators in the timer each occupy eight pixels.
            const int time_width = int(std::string_view(label).size()) * 8;
            draw_label(track.x - 12 - time_width, top + 4, label);
            SDL_SetRenderDrawColor(renderer, 66, 83, 98, 255);
            SDL_RenderFillRect(renderer, &track);
            const SDL_Rect fill{track.x, track.y,
                int(std::min(cmt_position_ms, cmt_duration_ms) * track.w / cmt_duration_ms), track.h};
            SDL_SetRenderDrawColor(renderer, 112, 176, 230, 255);
            SDL_RenderFillRect(renderer, &fill);
        }
        draw_label(584, top + 4, "EMM");
        const SDL_Rect lamp{620, top + 9, 6, 6};
        SDL_SetRenderDrawColor(renderer, emm_active ? 255 : 75, emm_active ? 92 : 54,
            emm_active ? 67 : 54, 255);
        SDL_RenderFillRect(renderer, &lamp);
    }

    static SdlMenu menu_at(int x)
    {
        return x >= 0 && x < text_width ? static_cast<SdlMenu>(std::upper_bound(tab_edges.begin(), tab_edges.end(), x) - tab_edges.begin()) : SdlMenu::None;
    }

    void draw_label(int x, int y, std::string_view label)
    {
        menu_points.clear();
        SDL_SetRenderDrawColor(renderer, 230, 240, 248, 255);
        for (std::size_t i = 0; i < label.size();) {
            char32_t code = static_cast<unsigned char>(label[i++]);
            if (code >= 0xe0 && code <= 0xef && i + 1 < label.size()) {
                code = ((code & 15) << 12) | ((static_cast<unsigned char>(label[i]) & 63) << 6) |
                    (static_cast<unsigned char>(label[i + 1]) & 63);
                i += 2;
            }
            if (x >= int(text_width) - 10) break;
            const auto* end = std::end(menu_glyphs);
            const auto* glyph = std::find_if(std::begin(menu_glyphs), end,
                [code](const MenuGlyph& item) { return item.code == code; });
            if (glyph == end) {
                x += 8;
                continue;
            }
            for (unsigned row = 0; row != 16; ++row) {
                for (unsigned col = 0; col != glyph->width; ++col) {
                    if (glyph->rows[row] & (1u << col)) menu_points.push_back({x + int(col), y + int(row)});
                }
            }
            x += glyph->width;
        }
        if (!menu_points.empty()) SDL_RenderDrawPoints(renderer, menu_points.data(), int(menu_points.size()));
    }

#ifndef __EMSCRIPTEN__
    // Keep UTF-8 characters intact when splitting the path into menu rows.
    static std::vector<std::string_view> path_rows(std::string_view path)
    {
        std::vector<std::string_view> rows;
        std::size_t start = 0;
        int width = 0;
        for (std::size_t i = 0; i < path.size(); ++i) {
            const auto c = static_cast<unsigned char>(path[i]);
            if ((c & 0xc0) == 0x80) continue;
            const int advance = c < 128 ? 8 : 16;
            if (width + advance > int(text_width) - 24) {
                const auto separator = path.find_last_of("/\\", i - 1);
                if (separator != std::string_view::npos && separator >= start)
                    i = separator + 1;
                rows.push_back(path.substr(start, i - start));
                start = i;
                width = 0;
                --i; // Recalculate the width at the new row start.
                continue;
            }
            width += advance;
        }
        if (start < path.size()) rows.push_back(path.substr(start));
        return rows;
    }

    void draw_disk_label(int x, int y, std::string_view text)
    {
#ifdef _WIN32
        // The bundled menu font covers only a small subset of Japanese.
        if (std::any_of(text.begin(), text.end(), [](unsigned char c) { return c >= 128; })) {
            const auto wide = std::filesystem::u8path(text.begin(), text.end()).wstring();
            const auto dc = CreateCompatibleDC(nullptr);
            const auto face = CreateFontW(-16, 0, 0, 0, FW_NORMAL, 0, 0, 0, SHIFTJIS_CHARSET,
                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY, FIXED_PITCH, L"MS Gothic");
            const auto bitmap = CreateBitmap(text_width, 16, 1, 1, nullptr);
            if (dc && face && bitmap) {
                const auto prev_font = SelectObject(dc, face);
                const auto prev_bitmap = SelectObject(dc, bitmap);
                SetTextColor(dc, RGB(255,255,255));
                SetBkColor(dc, RGB(0,0,0));
                PatBlt(dc, 0, 0, text_width, 16, BLACKNESS);
                TextOutW(dc, 0, 0, wide.data(), int(wide.size()));
                SelectObject(dc, prev_bitmap);
                SelectObject(dc, prev_font);
                std::array<unsigned char, text_width * 2> bits{};
                GetBitmapBits(bitmap, LONG(bits.size()), bits.data());
                menu_points.clear();
                for (int i = 0; i < int(text_width) * 16; ++i)
                    if (bits[i / 8] & (128 >> (i % 8)))
                        menu_points.push_back({x + i % int(text_width), y + i / int(text_width)});
                SDL_SetRenderDrawColor(renderer, 230, 240, 248, 255);
                SDL_RenderDrawPoints(renderer, menu_points.data(), int(menu_points.size()));
            }
            if (dc) DeleteDC(dc);
            if (bitmap) DeleteObject(bitmap);
            if (face) DeleteObject(face);
            if (dc && face && bitmap) return;
        }
#endif
        draw_label(x, y, text);
    }
#endif

    void draw_menu_bar(SdlMenu active)
    {
        const SDL_Rect bar{0, 0, text_width, menu_height};
        SDL_SetRenderDrawColor(renderer, 34, 45, 57, 255);
        SDL_RenderFillRect(renderer, &bar);
        constexpr std::array labels{"FILE", "FD1", "FD2", "FD3", "FD4", "HD1", "HD2", "CMT", "EXT", "OPT", "HELP"};
        for (unsigned i = 0; i < labels.size(); ++i) {
            const int left = tab_edges[i];
            if (int(active) == int(i) + 1) {
                const SDL_Rect selected{left, 0, tab_edges[i + 1] - left, menu_height};
                SDL_SetRenderDrawColor(renderer, 50, 80, 97, 255);
                SDL_RenderFillRect(renderer, &selected);
            }
            draw_label(left + 12, 4, labels[i]);
            if (i >= 1 && i <= unsigned(SdlMenu::Cmt) - 1) {
                const bool active_access = i <= disk_activity.size() ? disk_activity[i - 1] : cmt_active;
                const SDL_Rect lamp{left + 39, 9, 6, 6};
                SDL_SetRenderDrawColor(renderer, active_access ? 255 : 75, active_access ? 92 : 54,
                    active_access ? 67 : 54, 255);
                SDL_RenderFillRect(renderer, &lamp);
            }
        }
    }

    template<class MountFloppy, class ApplySetting>
    bool settings(SdlMenu menu, MountFloppy mount_floppy, ApplySetting apply_setting, bool once_boot = false)
    {
        set_mouse_capture(false);
        const std::array<unsigned, 5> speeds{50, 100, 200, 400, 0};
        std::string_view status;
        std::string path;
        bool entering_path = false;
        int new_disk_choice = 0;
        int joystick_player = -1;
        bool choosing_version = false;
        std::vector<std::string> version_lines;
#ifdef MZ2500_CORE_VERSION
        version_lines.emplace_back("Core v" MZ2500_CORE_VERSION);
#endif
        version_lines.emplace_back(loaded_ipl_revision.empty() ? "IPL ROM: No version ID" :
            "IPLC: " + loaded_ipl_revision.substr(11));
        version_lines.emplace_back(loaded_font_revision.empty() ? "KANJI ROM: Unrecognized" :
            "KANJIC: " + loaded_font_revision);
        bool choosing_boot_mode = false;
        bool choosing_rom = false;
        bool choosing_crt = false;
        bool choosing_compat_boot = once_boot;
        bool choosing_size = false, choosing_clock = false, choosing_skip = false;
        constexpr std::array<unsigned, 6> cpu_clocks{4000000,6000000,8000000,12000000,16000000,24000000};
        bool choosing_sound = false;
#ifdef __EMSCRIPTEN__
        constexpr bool volume_slider = false;
#else
        constexpr bool volume_slider = true;
#endif
        constexpr unsigned volume_rows = volume_slider ? 2 : sound_levels.size();
        int dragged_volume_row = -1;
        bool choosing_display = false;
        bool choosing_state = false;
        bool saving_state = false;
        std::string_view state_warning;
        unsigned confirm_slot = 0;
        std::size_t device_page = 0;
        int highlighted = -1;
#ifdef _WIN32
        constexpr int serial_option = 6;
        constexpr std::size_t serial_ports_per_page = 10;
        constexpr int serial_listen = 2;
        constexpr int serial_first_port = 3;
        constexpr int serial_next = serial_first_port + serial_ports_per_page;
        bool serial_listen_available = false;
        bool choosing_serial = false;
        bool choosing_serial_port = false;
        std::size_t serial_page = 0;
        std::vector<std::string> serial_ports;
#endif
        while (true) {
            const int display_offset = compatibility_display == 2 ? 1 : 0;
            const bool fd = menu >= SdlMenu::FD1 && menu <= SdlMenu::FD4;
            const bool hd = menu == SdlMenu::HD1 || menu == SdlMenu::HD2;
            const unsigned drive = fd ? unsigned(menu) - unsigned(SdlMenu::FD1) :
                hd ? unsigned(menu) - unsigned(SdlMenu::HD1) : 0;
            std::array<std::string_view, 19> choices{};
#ifdef _WIN32
            const std::string serial_label = "RS-232C: " +
                (serial_port.empty() ? std::string("Disconnected") :
                    serial_listening ? "Listening " + serial_port : serial_port);
#endif
            constexpr std::string_view separator = "-";
            const auto selectable = [&](int i) {
                if (choosing_version && i != int(version_lines.size())) return false;
#ifdef _WIN32
                if (choosing_serial && i == serial_listen && !serial_listen_available) return false;
#endif
                return !choices[i].empty() && choices[i] != separator;
            };
            std::array<bool, choices.size()> checked{};
            std::array<std::string, 7> device_labels{};
            std::vector<SDL_JoystickID> devices;
            std::vector<const char*> device_names;
            constexpr std::size_t devices_per_page = 5;
            if (fd) {
                choices = {"Mount D88...", "Eject", separator, "Write protect"};
                checked[3]=fdd_write_protected[drive];
#ifndef __EMSCRIPTEN__
                choices[4] = "New 2D D88...";
                choices[5] = "New 2DD D88...";
#endif
            }
            else if (hd) {
                choices = {"Mount HDD...", "Unmount", separator, "Write protect"};
                checked[3] = hdd_write_protected[drive];
            }
            else if (menu == SdlMenu::File) choices = {"CPU clock...", separator,
                "Speed x0.5", "Speed x1", "Speed x2", "Speed x4", "Speed unlimited", "Disable M1 Wait",
                separator, "Reset", "IPL Reset", separator, "Boot mode..."};
            else if (menu == SdlMenu::Ext) {
                choices = {share_drive == SlashDrive::Hos ? "PICO FILE (HOS:)" :
                    share_drive == SlashDrive::Host ? "PICO FILE (HOST:)" : "PICO FILE", "PICO MIDI", "EMM 1 MB Expansion", separator, "Initialize EMM + IPL..."};
                checked[0] = host_enabled;
                checked[1] = midi_enabled;
                checked[2] = emm_expansion;
            } else if (menu == SdlMenu::Cmt)
                choices = {"Insert tape...", "Play", "Stop", "Rewind", "Fast forward", "APSS forward", "APSS backward", "Eject"};
            else if (menu == SdlMenu::Help) choices = {"Version information..."};
            else choices = {"Window scale (reserved)", "Sound...",
                "Joystick input",
                "JOY1 device...", "JOY2 device..."};
            if (menu == SdlMenu::Option) {
                choices[13]="CRT H/L (IPL Reset)...";
                choices[14]="IPL boot target...";
#ifndef __EMSCRIPTEN__
                choices[0]="Frame Skip...";
                choices[11]="Window Size...";
                choices[12]="ROM settings...";
                choices[13]="CRT H/L (IPL Reset)...";
#endif
                choices[7]="Mouse capture (Ctrl+Enter)";
                checked[7]=mouse_captured();
                choices[8]="Mouse: IOCS coordinates";checked[8]=mouse_iocs;
                choices[9]="Mouse: Relative movement";checked[9]=!mouse_iocs;
                if(slash_ime.enabled){
                    choices[10]=slash_ime.available ? "Japanese IME (Shift+Convert)" : "Japanese IME unavailable";
                    checked[10]=slash_ime.active;
                }
                checked[2] = joysticks.enabled;
#ifdef _WIN32
                choices[serial_option] = serial_label;
#endif
                if (compatibility_display) {
                    choices[5] = "Display Mode...";
                }
            }
            if (menu == SdlMenu::File) {
                const auto speed = std::find(speeds.begin(), speeds.end(), speed_percent);
                if (speed != speeds.end()) checked[2 + (speed - speeds.begin())] = true;
                checked[7] = disable_m1_wait;
            }
#ifndef __EMSCRIPTEN__
            if (menu == SdlMenu::File) {
                choices[8] = feed.active() ? "Stop text input" : "Type text file...";
                choices[11] = "Slow text input";
                checked[11] = feed.slow;
                choices[13] = "Paste clipboard";
                choices[14] = "Debugger...";
                choices[15] = separator;
                choices[16] = "Save State...";
                choices[17] = "Load State...";
            }
#endif
#ifdef _WIN32
            if (choosing_serial) {
                choices = {};
                checked = {};
                if (choosing_serial_port) {
                    choices[1] = "Refresh COM ports";
                    const auto first = serial_page * serial_ports_per_page;
                    const auto end = std::min(first + serial_ports_per_page, serial_ports.size());
                    for (std::size_t i = first; i < end; ++i) {
                        if (serial_listening && serial_port == serial_ports[i]) continue;
                        choices[serial_first_port + i - first] = serial_ports[i];
                        checked[serial_first_port + i - first] = serial_port == serial_ports[i];
                    }
                    if (serial_ports.size() > serial_ports_per_page) choices[serial_next] = "Next page...";
                } else {
                    if (!serial_port.empty()) choices[0] = "Disconnect";
                    choices[1] = "Connect to existing port...";
                    choices[serial_listen] = serial_listen_available ? "Start COM listener" : "Listen (needs com0com)";
                    checked[serial_listen] = serial_listening;
                }
            } else
#endif
            if (choosing_compat_boot) {
                choices = {"AUTO", "HDD direct (H)", "SASI menu (SPACE)", "Select FD (F)"};
                checked = {}; checked[compat_boot_target] = true;
            } else if (choosing_state) {
                choices = {};
                checked = {};
                std::copy(state_labels.begin(), state_labels.end(), choices.begin());
#ifndef __EMSCRIPTEN__
            } else if (choosing_size) {
                choices = {"1x", "1.5x", "2x", "3x", "Full screen"};
                checked = {};
                const int size = window_size::current(window, text_width, text_height + menu_height + status_height);
                if (size >= 0) checked[size] = true;
                if (size == window_size::fullscreen) choices[size] = "Return to window";
#endif
            } else if (choosing_skip) {
                choices = {"Auto", "1/1", "1/2", "1/3", "1/4"};
                checked = {};
                checked[frame_divisor] = true;
            } else if (choosing_clock) {
                choices = {"CPU 4 MHz", "CPU 6 MHz", "CPU 8 MHz", "CPU 12 MHz", "CPU 16 MHz", "CPU 24 MHz"};
                checked = {};
                for (unsigned i=0;i<cpu_clocks.size();++i) checked[i]=z80_hz==cpu_clocks[i];
            } else if (choosing_crt) {
                choices = {"24kHz / H (400 lines)", "15kHz / L (200 lines)"};
                checked = {};
                if (boot_mode) choices[2] = "CRTC 16MHz mode (test)";
                checked[boot_mode && requested_virtual16 ? 2 : requested_crt_15khz ? 1 : 0] = true;
            } else if (choosing_rom) {
                choices = {"IPL ROM override", "KANJI ROM override", "Select IPL ROM...", "Select KANJI ROM..."};
                checked = {};
                checked[0] = rom_override_enabled[0];
                checked[1] = rom_override_enabled[1];
            } else if (choosing_boot_mode) {
                choices = {"MZ-2500", "MZ-2000", "MZ-80B"};
                checked = {};
                checked[boot_mode] = true;
            } else if (choosing_display) {
                choices[1 - display_offset] = "Green";
                choices[2 - display_offset] = "White";
                if (!display_offset) choices[0] = "Color";
                checked = {};
                checked[(green_monitor ? 1 : white_monitor || display_offset ? 2 : 0) - display_offset] = true;
            } else if (choosing_sound) {
                checked = {};
                if constexpr (volume_slider) {
                    choices[0] = "Volume";
                    choices[1] = "Tape";
                } else {
                    choices = {"Mute", "Volume 25%", "Volume 50%", "Volume 75%", "Volume 100%"};
                    for (unsigned i = 0; i < sound_levels.size(); ++i) checked[i] = sound_levels[i] == sound_volume;
                }
                if (uses_compatibility_tape_audio()) {
                    choices[volume_rows] = "Tape data sound";
                    checked[volume_rows] = compatibility_tape_audio;
                } else {
                    choices[volume_rows] = "Tape: R mono";
                    choices[volume_rows + 1] = "Tape: stereo";
                    choices[volume_rows + 2] = "Tape: mute";
                    checked[volume_rows + unsigned(tape_audio)] = true;
                }
            } else if (joystick_player >= 0) {
                choices = {};
                checked = {};
                const auto selected = joysticks.device_selection(joystick_player);
                const auto reserved = joysticks.device_selection(1 - joystick_player);
                devices = {SdlJoysticks::automatic, SdlJoysticks::disconnected};
                device_names = {"Automatic", "Disabled"};
                for (int index = 0; index < SDL_NumJoysticks(); ++index) {
                    const auto id = SDL_JoystickGetDeviceInstanceID(index);
                    if (id < 0 || id == reserved) continue;
                    devices.push_back(id);
                    const auto* name = SDL_JoystickNameForIndex(index);
                    device_names.push_back(name ? name : "Unnamed device");
                }
                const auto pages = std::max(std::size_t{1},
                    (devices.size() - 2 + devices_per_page - 1) / devices_per_page);
                device_page = std::min(device_page, pages - 1);
                const auto label_device = [&](std::size_t row, SDL_JoystickID id, const char* name) {
                    device_labels[row] = name;
                    choices[row] = device_labels[row];
                    checked[row] = selected == id;
                };
                label_device(0, devices[0], "Automatic");
                label_device(1, devices[1], "Disabled");
                const auto first = 2 + device_page * devices_per_page;
                for (std::size_t i = first; i < std::min(devices.size(), first + devices_per_page); ++i) {
                    label_device(i - first + 2, devices[i], device_names[i]);
                }
                if (pages > 1) choices[7] = "Next page...";
            }
#ifndef _WIN32
            if (fd || hd) choices[2] = "Enter path...";
#endif
            if (choosing_version) {
                choices = {};
                for (unsigned i = 0; i < version_lines.size(); ++i) choices[i] = version_lines[i];
                choices[version_lines.size()] = "Close";
            }
            const int count = int(choices.rend() - std::find_if(choices.rbegin(), choices.rend(),
                [](std::string_view choice) { return !choice.empty(); }));
            std::string_view media_label;
#ifdef _WIN32
            if (choosing_serial) media_label = serial_label;
#endif
#ifdef __EMSCRIPTEN__
            if (fd) media_label = floppy_names[drive].empty() ? "Empty" : std::string_view(floppy_names[drive]);
#else
            const auto* disk = fd ? &floppy_paths[drive] : hd ? &hdd_paths[drive] : nullptr;
            const auto disk_path = disk ? disk->u8string() : std::string{};
            const auto disk_name = disk ? disk->filename().u8string() : std::string{};
            if (disk) media_label = disk_name.empty() ? "Empty" : std::string_view(disk_name);
#endif
            if (choosing_version) media_label = "Version information";
            std::size_t label_width = media_label.size() * 8 + 28;
            if (menu == SdlMenu::Help)
                for (const auto label : choices) label_width = std::max(label_width, label.size() * 8 + 52);
            const int panel_width = int(std::clamp(label_width, std::size_t(232), std::size_t(text_width)));
            const int left = std::min(tab_edges[unsigned(menu) - 1], int(text_width) - panel_width);
            const SDL_Rect viewport{0, menu_height, text_width, text_height};
            const int spacing = menu == SdlMenu::File && !choosing_state && !choosing_boot_mode ? 20 : row_height;
            const int header_height = media_label.empty() ? 0 : spacing;
            const int first_row = menu_height + header_height;
            const SDL_Rect panel{left, menu_height, panel_width, header_height + count * spacing};
            const int volume_left = left + 66;
            const int volume_right = left + 178;
            const auto volume_for_row = [&](int row) -> unsigned& {
                return row == 0 ? sound_volume : tape_volume;
            };
            const auto set_volume_from_mouse = [&](int row, int x) {
                const int width = volume_right - volume_left;
                volume_for_row(row) = unsigned(
                    ((std::clamp(x, volume_left, volume_right) - volume_left) * 100 + width / 2) / width);
            };
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
            SDL_RenderClear(renderer);
            SDL_RenderCopy(renderer, texture, nullptr, &viewport);
            draw_menu_bar(menu);
            SDL_SetRenderDrawColor(renderer, 34, 45, 57, 255);
            SDL_RenderFillRect(renderer, &panel);
            if (highlighted >= 0 && highlighted < count && selectable(highlighted)) {
                const SDL_Rect row{left, first_row + highlighted * spacing, panel.w, spacing};
                SDL_SetRenderDrawColor(renderer, 42, 95, 160, 255);
                SDL_RenderFillRect(renderer, &row);
            }
            SDL_RenderSetClipRect(renderer, &panel);
            if (header_height) {
#ifndef __EMSCRIPTEN__
                if (disk) draw_disk_label(left + 10, menu_height + 4, media_label);
                else
#endif
                    draw_label(left + 10, menu_height + 4, media_label);
                SDL_SetRenderDrawColor(renderer, 66, 83, 98, 255);
                SDL_RenderDrawLine(renderer, left, first_row - 1, left + panel.w - 1, first_row - 1);
            }
            for (int i = 0; i < count; ++i) {
                const int top = first_row + i * spacing;
                if (volume_slider && choosing_sound && unsigned(i) < volume_rows) {
                    const auto volume = volume_for_row(i);
                    draw_label(left + 8, top + 4, choices[i]);
                    const int center = top + spacing / 2;
                    const int thumb_x = volume_left + (volume_right - volume_left) * int(volume) / 100;
                    const SDL_Rect track{volume_left, center - 1, volume_right - volume_left + 1, 3};
                    SDL_SetRenderDrawColor(renderer, 95, 113, 132, 255);
                    SDL_RenderFillRect(renderer, &track);
                    const SDL_Rect fill{volume_left, center - 1, thumb_x - volume_left + 1, 3};
                    const SDL_Rect thumb{thumb_x - 3, center - 5, 7, 11};
                    SDL_SetRenderDrawColor(renderer, 145, 207, 250, 255);
                    SDL_RenderFillRect(renderer, &fill);
                    SDL_RenderFillRect(renderer, &thumb);
                    draw_label(left + 190, top + 4, std::to_string(volume) + "%");
                    continue;
                }
                if (choices[i] == separator) {
                    SDL_SetRenderDrawColor(renderer, 66, 83, 98, 255);
                    SDL_RenderDrawLine(renderer, left + 10, top + spacing / 2, left + panel.w - 10, top + spacing / 2);
                    continue;
                }
                if (checked[i]) {
                    SDL_SetRenderDrawColor(renderer, 240, 242, 246, 255);
                    const SDL_Point mark[]{{left + 8, top + 11}, {left + 11, top + 14}, {left + 17, top + 7}};
                    SDL_RenderDrawLines(renderer, mark, 3);
                }
                draw_label(left + 26, top + 4, choices[i]);
            }
            SDL_RenderSetClipRect(renderer, nullptr);
            if (choosing_state && status.empty()) {
                std::snprintf(menu_status.data(), menu_status.size(), "%s",
                    saving_state ? "Save State: select a slot (#0-#9)." : "Load State: select a slot (#0-#9).");
            } else if (choosing_rom && status.empty()) {
                const auto index = highlighted >= 0 ? unsigned(highlighted) % 2 : 0;
                std::snprintf(menu_status.data(), menu_status.size(), "%s", rom_override_paths[index].empty()
                    ? "Unchecked: use roms defaults. Changes apply on IPL Reset." : rom_override_paths[index].c_str());
            } else if (choosing_boot_mode) {
                std::snprintf(menu_status.data(), menu_status.size(), "Choose boot mode. IPL Reset applies it.");
            } else if (choosing_sound) {
                std::snprintf(menu_status.data(), menu_status.size(), "%s", uses_compatibility_tape_audio()
                    ? "Tape data sound plays the data channel." : "Tape: R mono, L/R stereo, or mute.");
            } else if (menu == SdlMenu::File && status.empty()) {
                std::snprintf(menu_status.data(), menu_status.size(), "Z80 %.0f MHz   Speed %s%s",
                    z80_hz / 1000000.0, speed_label(), realtime_locked ? "   MIDI requires 1x" : "");
            } else if (joystick_player >= 0) {
                std::snprintf(menu_status.data(), menu_status.size(), "Select a device for JOY%d   Esc: Back", joystick_player + 1);
#ifdef _WIN32
            } else if (choosing_serial && status.empty()) {
                std::snprintf(menu_status.data(), menu_status.size(), "%s",
                    !choosing_serial_port ? "Esc: Back" : serial_ports.empty() ?
                        "No COM ports detected. Esc: Back" : "Choose a COM port to connect. Esc: Back");
#endif
            } else if (menu == SdlMenu::Option && status.empty()) {
                std::snprintf(menu_status.data(), menu_status.size(), "JOY1 %s %.23s   JOY2 %s %.23s",
                    joysticks.assignment(0), joysticks.name(0), joysticks.assignment(1), joysticks.name(1));
            } else {
                std::snprintf(menu_status.data(), menu_status.size(), "%s",
                    status.empty() ? "Esc closes menu" : status.data());
            }
            int footer_rows = entering_path ? 2 : 1;
#ifndef __EMSCRIPTEN__
            const auto rows = path_rows(disk_path);
            const bool show_status = rows.empty() || !status.empty() || entering_path;
            const int page_size = std::max(1, (menu_height + int(text_height) - panel.y - panel.h) / row_height - 2);
            const int pages = (int(rows.size()) + page_size - 1) / page_size;
            const int first = pages > 1 ? int(SDL_GetTicks() / 4000 % pages) * page_size : 0;
            const int visible = std::min(page_size, int(rows.size()) - first);
            footer_rows += visible - int(!show_status);
#endif
            const SDL_Rect footer{0, menu_height + int(text_height) - row_height * footer_rows, text_width,
                row_height * footer_rows};
            SDL_SetRenderDrawColor(renderer, 34, 45, 57, 255);
            SDL_RenderFillRect(renderer, &footer);
#ifndef __EMSCRIPTEN__
            for (int i = 0; i < visible; ++i)
                draw_disk_label(12, footer.y + (footer_rows - visible + i) * row_height + 4, rows[first + i]);
            if (show_status)
#endif
                draw_label(12, footer.y + 4, menu_status.data());
            if (entering_path) draw_label(12, footer.y + row_height + 4, path);
            draw_status_bar();
            if (!state_confirmations.empty()) {
                const SDL_Rect popup{28, 132, 584, 166};
                SDL_SetRenderDrawColor(renderer, 36, 44, 57, 255);
                SDL_RenderFillRect(renderer, &popup);
                SDL_SetRenderDrawColor(renderer, 246, 175, 90, 255);
                SDL_RenderDrawRect(renderer, &popup);
                draw_label(46, 148, "LOAD STATE: CONFIGURATION DIFFERS");
                for (unsigned i = 0; i < state_confirmations.size(); ++i)
                    draw_label(46, 177 + 24 * i, state_confirmations[i]);
                draw_label(46, 270, "Y: Continue   Enter / Esc: Cancel");
            } else if (!state_warning.empty()) {
                const SDL_Rect popup{42, 150, 556, 135};
                SDL_SetRenderDrawColor(renderer, 36, 44, 57, 255);
                SDL_RenderFillRect(renderer, &popup);
                SDL_SetRenderDrawColor(renderer, 246, 175, 90, 255);
                SDL_RenderDrawRect(renderer, &popup);
                draw_label(64, 170, "STATE OPERATION PAUSED");
                draw_label(64, 200, state_warning);
                draw_label(64, 226, "Wait for transfer to finish. Then retry.");
                draw_label(64, 252, "Enter / Esc: resume emulation");
            }
            SDL_RenderPresent(renderer);

            SDL_Event event{};
#ifndef __EMSCRIPTEN__
            if (pages > 1) {
                if (!SDL_WaitEventTimeout(&event, 250)) continue;
            } else
#endif
            if (!wait_event(event, true)) {
                SDL_StopTextInput();
                break;
            }
            if (close_requested(event)) {
                SDL_StopTextInput();
                return false;
            }
            joysticks.handle(event);
            if (!state_confirmations.empty()) {
                if (event.type == SDL_KEYDOWN && !event.key.repeat) {
                    const auto key = event.key.keysym.scancode;
                    if (key == SDL_SCANCODE_Y || key == SDL_SCANCODE_ESCAPE || key == SDL_SCANCODE_RETURN) {
                        state_confirmations.clear();
                        status = key == SDL_SCANCODE_Y
                            ? apply_setting(SdlSetting::LoadState, confirm_slot, "confirmed")
                            : "Load canceled.";
                        if (status.substr(0, 5) == "PICO ") state_warning = status;
                    }
                }
                if (event.type == SDL_DROPFILE) SDL_free(event.drop.file);
                continue;
            }
            if (!state_warning.empty()) {
                if (event.type == SDL_KEYDOWN && !event.key.repeat &&
                    (event.key.keysym.scancode == SDL_SCANCODE_ESCAPE ||
                        event.key.keysym.scancode == SDL_SCANCODE_RETURN)) {
                    state_warning = {};
                    break;
                }
                if (event.type == SDL_DROPFILE) SDL_free(event.drop.file);
                continue;
            }
            if (event.type == SDL_KEYUP && event.key.keysym.scancode == SDL_SCANCODE_F12) menu_key_down = false;
            const auto mount = [&](const char* value) {
                if (fd) return mount_floppy(drive, value) ? "FD mounted." : "Cannot open this D88 image.";
                return apply_setting(SdlSetting::HardDisk, drive, value);
            };
            if (event.type == SDL_DROPFILE) {
                if (menu == SdlMenu::Cmt) status = apply_setting(SdlSetting::InsertTape, 0, event.drop.file);
                else status = fd || hd ? mount(event.drop.file) : "Open a drive menu before dropping an image.";
                SDL_free(event.drop.file);
                entering_path = false;
                new_disk_choice = 0;
                SDL_StopTextInput();
                continue;
            }
            if (entering_path) {
                if (event.type == SDL_TEXTINPUT) path += event.text.text;
                if (event.type == SDL_KEYDOWN) {
                    const auto key = event.key.keysym.scancode;
                    if (key == SDL_SCANCODE_BACKSPACE && !path.empty()) {
                        auto end = path.size() - 1;
                        while (end && (static_cast<unsigned char>(path[end]) & 0xc0) == 0x80) --end;
                        path.resize(end);
                    }
                    if (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_ESCAPE) {
                            if (key == SDL_SCANCODE_ESCAPE) status = "Canceled.";
                        else if (new_disk_choice) status = apply_setting(
                            new_disk_choice == 4 ? SdlSetting::New2D : SdlSetting::New2DD, drive, path.c_str());
                        else status = mount(path.c_str());
                        new_disk_choice = 0;
                        entering_path = false;
                        SDL_StopTextInput();
                    }
                }
                continue;
            }
            if (volume_slider && choosing_sound) {
                if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_FOCUS_LOST)
                    dragged_volume_row = -1;
                if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT &&
                    event.button.y >= first_row && event.button.y < first_row + int(volume_rows) * spacing &&
                    event.button.x >= volume_left - 5 && event.button.x <= volume_right + 5) {
                    highlighted = dragged_volume_row = (event.button.y - first_row) / spacing;
                    set_volume_from_mouse(dragged_volume_row, event.button.x);
                    continue;
                }
                if (dragged_volume_row >= 0 && event.type == SDL_MOUSEMOTION) {
                    set_volume_from_mouse(dragged_volume_row, event.motion.x);
                    continue;
                }
                if (dragged_volume_row >= 0 && event.type == SDL_MOUSEBUTTONUP &&
                    event.button.button == SDL_BUTTON_LEFT) {
                    set_volume_from_mouse(dragged_volume_row, event.button.x);
                    dragged_volume_row = -1;
                    continue;
                }
                if (unsigned(highlighted) < volume_rows && event.type == SDL_KEYDOWN) {
                    const auto key = event.key.keysym.scancode;
                    if (key == SDL_SCANCODE_LEFT || key == SDL_SCANCODE_RIGHT) {
                        auto& volume = volume_for_row(highlighted);
                        volume = unsigned(std::clamp(int(volume) + (key == SDL_SCANCODE_LEFT ? -1 : 1), 0, 100));
                        continue;
                    }
                }
            }
            int choice = -1;
            if (event.type == SDL_KEYDOWN && !event.key.repeat) {
                const auto key = event.key.keysym.scancode;
#ifdef _WIN32
                if (key == SDL_SCANCODE_ESCAPE && choosing_serial) {
                    if (choosing_serial_port) {
                        choosing_serial_port = false;
                        highlighted = 1;
                    } else {
                        choosing_serial = false;
                        highlighted = serial_option;
                    }
                    status = {};
                    continue;
                }
#endif
                if (key == SDL_SCANCODE_ESCAPE && choosing_display) {
                    choosing_display = false;
                    highlighted = 5;
                    continue;
                }
                if (key == SDL_SCANCODE_ESCAPE && choosing_sound) {
                    choosing_sound = false;
                    dragged_volume_row = -1;
                    highlighted = 1;
                    continue;
                }
                if (key == SDL_SCANCODE_ESCAPE && (choosing_size || choosing_clock || choosing_skip)) {
                    choosing_size = choosing_clock = choosing_skip = false;
                    highlighted = 0;
                    continue;
                }
                if (key == SDL_SCANCODE_ESCAPE && choosing_version) { choosing_version = false; highlighted = 0; continue; }
                if (key == SDL_SCANCODE_ESCAPE && choosing_compat_boot) {
                    if (once_boot) break;
                    choosing_compat_boot=false; highlighted=14; continue;
                }
                if (key == SDL_SCANCODE_ESCAPE && choosing_crt) { choosing_crt = false; highlighted = 13; continue; }
                if (key == SDL_SCANCODE_ESCAPE && choosing_rom) { choosing_rom = false; highlighted = 12; continue; }
                if (key == SDL_SCANCODE_ESCAPE && choosing_boot_mode) {
                    choosing_boot_mode = false;
                    highlighted = 12;
                    continue;
                }
                if (key == SDL_SCANCODE_ESCAPE && joystick_player >= 0) {
                    highlighted = joystick_player + 3;
                    joystick_player = -1;
                    continue;
                }
                if (key == SDL_SCANCODE_ESCAPE || key == SDL_SCANCODE_F12) {
                    menu_key_down = key == SDL_SCANCODE_F12;
                    break;
                }
                if (key >= SDL_SCANCODE_1 && key <= SDL_SCANCODE_9) choice = key - SDL_SCANCODE_1;
                if (key == SDL_SCANCODE_0) choice = choosing_state ? 0 : 9;
                else if (choosing_state && choice >= 0) ++choice;
                if (key == SDL_SCANCODE_RETURN) choice = highlighted;
                if (key == SDL_SCANCODE_UP || key == SDL_SCANCODE_DOWN) {
                    const int step = key == SDL_SCANCODE_UP ? -1 : 1;
                    if (highlighted < 0) highlighted = step > 0 ? count - 1 : 0;
                    do { highlighted = (highlighted + step + count) % count; }
                    while (!selectable(highlighted));
                }
            } else if (event.type == SDL_MOUSEMOTION) {
                const auto x = event.motion.x;
                const auto y = event.motion.y;
                highlighted = x >= panel.x && x < panel.x + panel.w &&
                    y >= first_row && y < panel.y + panel.h ? (y - first_row) / spacing : -1;
            } else if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT) {
                const auto x = event.button.x;
                const auto y = event.button.y;
                if (y < menu_height) {
                    const auto next = menu_at(x);
                    if (next == SdlMenu::None || next == menu) break;
                    menu = next;
                    choosing_rom = choosing_crt = choosing_compat_boot = once_boot = false;
                    choosing_boot_mode = choosing_version = false;
                    choosing_size = choosing_clock = choosing_skip = false;
                    choosing_sound = false;
                    choosing_display = false;
#ifdef _WIN32
                    choosing_serial = false;
#endif
                    choosing_state = false;
                    joystick_player = -1;
                    highlighted = -1;
                    status = {};
                    continue;
                }
                if (x < panel.x || x >= panel.x + panel.w || y >= panel.y + panel.h) break;
                if (y < first_row) continue;
                choice = (y - first_row) / spacing;
            }
            if (choice < 0 || choice >= count || !selectable(choice)) continue;
#ifdef _WIN32
            if (choosing_serial) {
                if (choice == 0) {
                    status = apply_setting(SdlSetting::DisconnectSerial, 0, nullptr);
                    highlighted = -1;
                } else if (choice == 1) {
                    choosing_serial_port = true;
                    serial_ports = WindowsSerial::ports();
                    serial_page = 0;
                    status = {};
                } else if (choice == serial_listen) {
                    status = apply_setting(SdlSetting::ListenSerial, 0, nullptr);
                } else if (choice == serial_next) {
                    serial_page = (serial_page + 1) %
                        ((serial_ports.size() + serial_ports_per_page - 1) / serial_ports_per_page);
                } else {
                    const auto& port = serial_ports[serial_page * serial_ports_per_page + choice - serial_first_port];
                    status = apply_setting(SdlSetting::ConnectSerial, 0, port.c_str());
                    if (!serial_listening && serial_port == port) {
                        choosing_serial_port = false;
                        highlighted = 1;
                    }
                }
                continue;
            }
            if (!choosing_crt && menu == SdlMenu::Option && choice == serial_option) {
                choosing_serial = true;
                choosing_serial_port = false;
                serial_listen_available = !com0com_listener::setup_path().empty();
                highlighted = -1;
                status = {};
                continue;
            }
#endif
            if (menu == SdlMenu::Help) {
#ifdef __EMSCRIPTEN__
                EM_ASM({Module.versionInformation?.();});
                break;
#else
                if (choosing_version) break;
                choosing_version = true;
                highlighted = int(version_lines.size());
                continue;
#endif
            }
            if (choosing_state) {
                status = apply_setting(saving_state ? SdlSetting::SaveState : SdlSetting::LoadState,
                    unsigned(choice), nullptr);
                confirm_slot = unsigned(choice);
                if (status.substr(0, 5) == "PICO " || status.substr(0, 4) == "FDD ") state_warning = status;
#ifndef __EMSCRIPTEN__
            } else if (choosing_size) {
                if (set_window_size(choice)) break;
                status = "Cannot change window size.";
#endif
            } else if (choosing_skip) {
                set_frame_skip(unsigned(choice));
                choosing_skip = false;
                highlighted = 0;
            } else if (choosing_clock) {
                z80_hz = cpu_clocks[choice];
                choosing_clock = false;
                highlighted = 0;
            } else if (choosing_compat_boot) {
                status=apply_setting(once_boot?SdlSetting::CompatBootOnce:SdlSetting::CompatBootDefault,unsigned(choice),nullptr);
                if(once_boot && compat_boot_restart_pending)break;
                if(!once_boot){choosing_compat_boot=false;highlighted=14;}
            } else if (choosing_crt) {
                const bool previous = requested_crt_15khz, old16 = requested_virtual16;
                status = apply_setting(SdlSetting::CrtMode, unsigned(choice), nullptr);
                if (old16 != requested_virtual16 || previous != requested_crt_15khz) break;
            } else if (choosing_rom) {
#ifndef __EMSCRIPTEN__
                const unsigned index = unsigned(choice) % 2;
                const bool selecting = choice >= 2 || (!rom_override_enabled[index] && rom_override_paths[index].empty());
                std::string selected;
                if (selecting) { selected = choose_image(false, false, false, false, true); if (selected.empty()) continue; }
                const auto action = selecting ? (index ? SdlSetting::SelectKanjiRom : SdlSetting::SelectIplRom)
                    : (index ? SdlSetting::ToggleKanjiRom : SdlSetting::ToggleIplRom);
                status = apply_setting(action, 0, selecting ? selected.c_str() : nullptr);
#endif
            } else if (choosing_boot_mode) {
                status = apply_setting(SdlSetting::BootMode, unsigned(choice), nullptr);
#ifndef __EMSCRIPTEN__
                break; // Expose the IPL button immediately after staging the mode.
#else
                choosing_boot_mode = false;
                highlighted = 12;
#endif
            } else if (choosing_display) {
                green_monitor = choice + display_offset == 1;
                white_monitor = choice + display_offset == 2;
                choosing_display = false;
                highlighted = 5;
            } else if (choosing_sound) {
                if (unsigned(choice) < volume_rows) {
                    if constexpr (volume_slider) continue;
                    else sound_volume = sound_levels[choice];
                }
                else if (uses_compatibility_tape_audio()) compatibility_tape_audio = !compatibility_tape_audio;
                else tape_audio = SdlTapeAudio(unsigned(choice) - volume_rows);
                clear_audio();
            } else if (joystick_player >= 0) {
                if (choice == 7) {
                    const auto pages = (devices.size() - 2 + devices_per_page - 1) / devices_per_page;
                    device_page = (device_page + 1) % pages;
                } else {
                    const auto index = choice < 2 ? std::size_t(choice) : device_page * devices_per_page + choice;
                    if (joysticks.select_device(joystick_player, devices[index])) {
                        highlighted = joystick_player + 3;
                        joystick_player = -1;
                    }
                }
            } else if (fd || hd) {
                if (fd && (choice == 4 || choice == 5)) {
#ifdef _WIN32
                    path = choose_image(true, false, true);
                    status = path.empty() ? "Canceled." : apply_setting(
                        choice == 4 ? SdlSetting::New2D : SdlSetting::New2DD, drive, path.c_str());
#else
                    path.clear();
                    new_disk_choice = choice;
                    entering_path = true;
                    status = "Enter the path for the new D88, then press Enter.";
                    SDL_StartTextInput();
#endif
                } else if (choice == 0) {
#ifdef __EMSCRIPTEN__
                    EM_ASM({ Module.chooseMedia($0); }, int(drive + (fd ? 1 : 5)));
                    break;
#else
                    path = choose_image(fd);
                    if (!path.empty()) {
                        status = mount(path.c_str());
                        continue;
                    }
                    status = "Mount canceled.";
#endif
                } else if (choice == 3) {
                    status = apply_setting(fd ? SdlSetting::ToggleFddProtection : SdlSetting::ToggleHddProtection, drive, nullptr);
                } else if (choice == 2) {
                    path.clear();
                    entering_path = true;
                    status = "Type an image path or drop the file. Enter mounts.";
                    SDL_StartTextInput();
                } else if (fd) {
                    status = mount_floppy(drive, nullptr) ? "FD ejected." : "FD is writing. Eject canceled.";
                } else {
                    status = apply_setting(SdlSetting::EjectHardDisk, drive, nullptr);
                }
            } else if (menu == SdlMenu::File) {
#ifndef __EMSCRIPTEN__
                if (choice == 8) {
                    if (feed.active()) { feed.cancel(); refresh_window_title(); break; }
                    if (slash_ime.active) { status = "Turn off Japanese IME first."; continue; }
                    auto path = choose_image(false, false, false, true);
                    if (path.empty()) continue;
                    std::ifstream input(std::filesystem::u8path(path), std::ios::binary);
                    std::string data(TextFeed::limit + 1, ' ');
                    input.read(data.data(), data.size());
                    if (!input.is_open() || input.bad()) { status = "Cannot read text file."; continue; }
                    data.resize(input.gcount());
                    if (const char* error = feed.start(data)) { status = error; continue; }
                    break;
                }
                if (choice == 13) {
                    if (slash_ime.active) { status = "Turn off Japanese IME first."; continue; }
                    if (feed.active()) { status = "Text input in progress. Esc to stop."; continue; }
                    char* text = SDL_GetClipboardText();
                    const char* error = text ? feed.start(text) : "Cannot read clipboard.";
                    SDL_free(text);
                    if (error) { status = error; continue; }
                    refresh_window_title();
                    break;
                }
                if (choice == 11) { feed.slow = !feed.slow; continue; }
#endif
                if (choice == 9 || choice == 10) {
                    apply_setting(choice == 10 ? SdlSetting::IplReset : SdlSetting::Reset, 0, nullptr);
                    break;
                }
                else if (choice == 14) {
                    status = apply_setting(SdlSetting::Debugger, 0, nullptr);
                    break;
                } else if (choice >= 16) {
                    choosing_state = true;
                    saving_state = choice == 16;
                    status = {};
                    highlighted = -1;
                } else if (choice == 7) disable_m1_wait = !disable_m1_wait;
                else if (choice == 0) { choosing_clock = true; highlighted = -1; }
                else if (choice == 12) {
                    choosing_boot_mode = true;
                    highlighted = int(boot_mode);
                }
                else if (!realtime_locked) {
                    speed_percent = speeds[choice - 2];
                    clear_audio();
                }
            } else if (menu == SdlMenu::Ext) {
                if (choice == 4) {
                    const auto* result = apply_setting(SdlSetting::InitializeEmm, 0, nullptr);
                    if (!result) break;
                    status = result;
                    continue;
                }
                constexpr std::array actions{SdlSetting::ToggleHost, SdlSetting::ToggleMidi, SdlSetting::ToggleEmmExpansion};
                status = apply_setting(actions[choice], 0, nullptr);
            } else if (menu == SdlMenu::Cmt) {
                constexpr std::array tape_actions{SdlSetting::InsertTape, SdlSetting::PlayTape,
                    SdlSetting::StopTape, SdlSetting::RewindTape, SdlSetting::FastForwardTape,
                    SdlSetting::NextTapeMarker, SdlSetting::PreviousTapeMarker, SdlSetting::EjectTape};
                if (choice == 0) {
#ifdef __EMSCRIPTEN__
                    EM_ASM({ Module.chooseMedia(7); });
                    break;
#else
                    path = choose_image(false, true);
                    status = path.empty() ? "Insert canceled." :
                        apply_setting(SdlSetting::InsertTape, 0, path.c_str());
#endif
                } else status = apply_setting(tape_actions[choice], 0, nullptr);
            }
#ifndef __EMSCRIPTEN__
            else if (menu == SdlMenu::Option && choice == 0) {
                choosing_skip = true;
                highlighted = int(frame_divisor);
            } else if (menu == SdlMenu::Option && choice == 12) {
                choosing_rom = true;
                highlighted = -1;
                status = {};
            } else if (menu == SdlMenu::Option && choice == 11) {
                choosing_size = true;
                highlighted = std::max(0, window_size::current(window, text_width, text_height + menu_height + status_height));
            }
#endif
            else if(menu==SdlMenu::Option && choice==13){ choosing_crt=true; highlighted=requested_crt_15khz?1:0; status={}; }
            else if(menu==SdlMenu::Option && choice==14){
                if(!compat_boot_available)status="Requires compatible IPL in MZ-2500 mode.";
                else {choosing_compat_boot=true;highlighted=int(compat_boot_target);status={};}
            }
            else if(menu==SdlMenu::Option && (choice==8||choice==9)){mouse_iocs=choice==8;}
            else if(menu==SdlMenu::Option && choice==10){
                slash_ime.pending=false;
                if(slash_ime.toggle(window))refresh_window_title();
                break;
            }
            else if(menu==SdlMenu::Option && choice==7){set_mouse_capture(true);break;}
            else if (menu == SdlMenu::Option && choice == 1) {
                choosing_sound = true;
                highlighted = volume_slider ? 0 : -1;
            } else if (menu == SdlMenu::Option && choice == 2) joysticks.enabled = !joysticks.enabled;
            else if (menu == SdlMenu::Option && (choice == 3 || choice == 4)) {
                joystick_player = choice - 3;
                device_page = 0;
                highlighted = -1;
            } else if (menu == SdlMenu::Option && choice == 5) {
                choosing_display = true;
                highlighted = (green_monitor ? 1 : white_monitor || display_offset ? 2 : 0) - display_offset;
            }
        }
        next_frame = SDL_GetPerformanceCounter();
        reset_execution_rate();
        SDL_Event focus{};
        focus.type = SDL_WINDOWEVENT;
        focus.window.event = SDL_WINDOWEVENT_FOCUS_LOST;
        keyboard.handle(focus);
        return true;
    }
    void clear_audio()
    {
        if (!audio_device || !audio_stream) return;
        SDL_PauseAudioDevice(audio_device, 1);
        SDL_ClearQueuedAudio(audio_device);
        SDL_AudioStreamClear(audio_stream);
    }
    const char* speed_label() const
    {
        switch (speed_percent) {
        case 0: return "Unlimited";
        case 50: return "0.5x";
        case 200: return "2x";
        case 400: return "4x";
        default: return "1x";
        }
    }
#ifndef _WIN32
    std::string choose_image(bool floppy, bool tape = false, bool = false, bool text_file = false, bool rom_file = false)
    {
        namespace fs = std::filesystem;
        struct Entry {
            fs::path path;
            bool directory;
        };
        std::error_code error;
        auto& last_directory = text_file ? text_directory : tape ? tape_directory : floppy ? floppy_directory : hard_disk_directory;
        auto directory = last_directory.empty() ? fs::current_path(error) : last_directory;
        if (error) return {};
        const std::string_view extension = tape ? ".wav" : floppy ? ".d88" : ".hdd";
        constexpr int list_top = 64;
        constexpr int page_rows = 13;
        std::vector<Entry> entries;
        int selected = 0, first = 0;
        const auto refresh = [&] {
            entries.clear();
            error.clear();
            for (fs::directory_iterator it(directory, fs::directory_options::skip_permission_denied, error), end;
                !error && it != end; it.increment(error)) {
                std::error_code item_error;
                const auto& item = *it;
                const bool is_dir = item.is_directory(item_error);
                if (is_dir) {
                    entries.push_back({item.path(), true});
                } else if (item.is_regular_file(item_error)) {
                    auto suffix = item.path().extension().string();
                    for (auto& ch : suffix) if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
                    if (rom_file || text_file || suffix == extension || (tape && suffix == ".mzt")) entries.push_back({item.path(), false});
                }
            }
            std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
                if (a.directory != b.directory) return a.directory;
                return a.path.filename() < b.path.filename();
            });
            if (directory.has_parent_path() && directory.parent_path() != directory)
                entries.insert(entries.begin(), {directory.parent_path(), true});
            selected = first = 0;
        };
        refresh();
        while (true) {
            const int count = static_cast<int>(entries.size());
            SDL_SetRenderDrawColor(renderer, 24, 34, 45, 255);
            SDL_RenderClear(renderer);
            draw_label(12, 8, rom_file ? "Select ROM image" : text_file ? "Select ASCII text file" : tape ? "Select WAV or MZT tape" : floppy ? "Select D88 image" : "Select HDD image");
            draw_label(12, 34, directory.u8string());
            for (int row = 0; row < page_rows && first + row < count; ++row) {
                const auto index = first + row;
                const int y = list_top + row * row_height;
                if (index == selected) {
                    const SDL_Rect highlight{8, y, int(text_width) - 16, row_height};
                    SDL_SetRenderDrawColor(renderer, 50, 80, 97, 255);
                    SDL_RenderFillRect(renderer, &highlight);
                }
                const auto& entry = entries[index];
                const auto name = entry.path == directory.parent_path()
                    ? std::string("..") : entry.path.filename().u8string();
                draw_label(16, y + 4, entry.directory ? "[" + name + "]" : name);
            }
            draw_label(12, 392, "Click or Enter to open   Backspace: parent   Esc: cancel");
            draw_status_bar();
            SDL_RenderPresent(renderer);

            SDL_Event event{};
            wait_event(event);
            joysticks.handle(event);
            if (close_requested(event)) {
                SDL_PushEvent(&event);
                return {};
            }
            if (event.type == SDL_DROPFILE) {
                std::string path(event.drop.file);
                SDL_free(event.drop.file);
                return path;
            }
            bool open_entry = false;
            if (event.type == SDL_KEYDOWN) {
                const auto key = event.key.keysym.scancode;
                if (key == SDL_SCANCODE_ESCAPE) return {};
                if (key == SDL_SCANCODE_BACKSPACE) {
                    directory = directory.parent_path();
                    refresh();
                    continue;
                }
                if (key == SDL_SCANCODE_DOWN) ++selected;
                else if (key == SDL_SCANCODE_UP) --selected;
                else if (key == SDL_SCANCODE_PAGEDOWN) selected += page_rows;
                else if (key == SDL_SCANCODE_PAGEUP) selected -= page_rows;
                else if (key == SDL_SCANCODE_RETURN) open_entry = true;
            } else if (event.type == SDL_MOUSEWHEEL) {
                selected += 3 * event.wheel.y * (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? 1 : -1);
            } else if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT &&
                event.button.y >= list_top && event.button.y < list_top + page_rows * row_height) {
                const auto index = first + (event.button.y - list_top) / row_height;
                if (index < count) {
                    selected = index;
                    open_entry = true;
                }
            }
            if (count == 0) continue;
            selected = std::clamp(selected, 0, count - 1);
            first = std::clamp(first, std::max(0, selected - page_rows + 1), selected);
            if (!open_entry) continue;
            const auto& entry = entries[selected];
            if (entry.directory) {
                directory = entry.path;
                refresh();
            } else {
                last_directory = directory;
                return entry.path.u8string();
            }
        }
    }
    std::filesystem::path floppy_directory, hard_disk_directory, tape_directory, text_directory;
#else
    std::string choose_image(bool floppy, bool tape = false, bool saving = false, bool text_file = false, bool rom_file = false)
    {
        std::array<wchar_t, 32768> path{};
        SDL_SysWMinfo info{};
        SDL_VERSION(&info.version);
        OPENFILENAMEW picker{};
        picker.lStructSize = sizeof(picker);
        if (SDL_GetWindowWMInfo(window, &info)) picker.hwndOwner = info.info.win.window;
        picker.lpstrFilter = rom_file ? L"ROM image\0*.rom\0All files\0*.*\0" : text_file ? L"ASCII text\0*.txt;*.bas;*.sl;*.asm\0All files\0*.*\0" : tape ? L"CMT tape (WAV, MZT)\0*.wav;*.mzt\0All files\0*.*\0" :
            floppy ? L"D88 image\0*.d88\0All files\0*.*\0" :
            L"HDD image\0*.hdd\0All files\0*.*\0";
        picker.lpstrFile = path.data();
        picker.nMaxFile = DWORD(path.size());
        picker.Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (saving) {
            picker.lpstrDefExt = L"d88";
            picker.lpstrTitle = L"Create a new D88";
            if (!GetSaveFileNameW(&picker)) return {};
        } else {
            picker.Flags |= OFN_FILEMUSTEXIST;
            if (!GetOpenFileNameW(&picker)) return {};
        }
        const int size = WideCharToMultiByte(CP_UTF8, 0, path.data(), -1, nullptr, 0, nullptr, nullptr);
        if (size <= 1) return {};
        std::string utf8(size, '\0');
        WideCharToMultiByte(CP_UTF8, 0, path.data(), -1, utf8.data(), size, nullptr, nullptr);
        utf8.pop_back();
        return utf8;
    }

    static void SDLCALL trace_raw_kana(void* data, void* hwnd, unsigned message, Uint64 vk, Sint64 param)
    {
        // Windows can consume Convert before SDL generates a key event.
        auto& self=*static_cast<SdlTerminal*>(data);
        if((message==WM_KEYDOWN || message==WM_SYSKEYDOWN) && !(param & (1LL<<30))
            && (vk==VK_CONVERT || ((param>>16)&255)==0x79) && (GetKeyState(VK_SHIFT)&0x8000)
            && self.slash_ime.available && SDL_GetKeyboardFocus()==self.window && hwnd==GetFocus())
            self.slash_ime.pending=true;
        if (message != WM_INPUT) return;
        RAWINPUT input{};
        UINT size = sizeof(input);
        if (GetRawInputData(reinterpret_cast<HRAWINPUT>(param), RID_INPUT, &input, &size,
            sizeof(input.header)) == UINT(-1) || input.header.dwType != RIM_TYPEKEYBOARD) return;
        const auto& key = input.data.keyboard;
        if (key.MakeCode == 0x70 || key.VKey == VK_KANA ||
            key.VKey == VK_DBE_HIRAGANA || key.VKey == VK_DBE_KATAKANA) {
            std::fprintf(stderr, "KANA RAW scan=%02X vk=%02X flags=%02X time=%u\n",
                unsigned(key.MakeCode), unsigned(key.VKey), unsigned(key.Flags), SDL_GetTicks());
        }
    }
#endif
    void paint_rows(std::uint8_t* pixels, const RasterText& text, const GraphicsFrame& graphics,
        unsigned from_y, unsigned to_y)
    {
        if (text.compatibility_mode & 2) {
            const unsigned scale = 80 / text.columns;
            const bool mode80b = text.compatibility_mode == 2;
            for (unsigned y = from_y; y < to_y; ++y) {
                const unsigned line = y / 2;
                for (unsigned column = 0; column < text.columns; ++column) {
                    const auto code = text.text ? text.text[(line / 8) * text.columns + column] : 0;
                    // 80B codes A0–FE are reverse video versions of 20–7E.
                    const bool inverse = mode80b && code >= 0xa0 && code <= 0xfe;
                    const auto glyph_code = inverse ? code & 0x7f : code;
                    const auto glyph = text.text ? font[0x6018 + glyph_code * 0x20 + (line & 7)] ^ (inverse ? 0xff : 0) : 0;
                    for (unsigned x = 0; x < 8 * scale; ++x) {
                        const unsigned output_x = column * 8 * scale + x;
                        const bool text_pixel = glyph & (0x80 >> (x / scale));
                        auto* pixel = pixels + (y * text_width + output_x) * 3;
                        if (mode80b) {
                            const unsigned byte = line * 40 + output_x / 16;
                            const unsigned mask = 1u << ((output_x / 2) & 7);
                            const bool graphics_pixel =
                                ((text.compatibility_graphics_mask & 1) && (graphics.compatibility_byte(0, byte) & mask)) ||
                                ((text.compatibility_graphics_mask & 2) && (graphics.compatibility_byte(1, byte) & mask));
                            const auto intensity = text_pixel || graphics_pixel ? 255 : 0;
                            pixel[0] = pixel[2] = green_monitor ? 0 : intensity;
                            pixel[1] = intensity;
                            continue;
                        }
                        unsigned color = 0;
                        const unsigned byte = line * 80 + output_x / 8;
                        for (unsigned bit = 0; bit < 3; ++bit) {
                            if ((text.compatibility_graphics_mask & (1u << bit)) &&
                                (graphics.compatibility_byte(bit + 1, byte) & (1u << (output_x & 7))))
                                color |= 1u << bit;
                        }
                        if (text_pixel && (!color || !(text.compatibility_foreground & 8)))
                            color = text.compatibility_foreground & 7;
                        else if (!color) color = text.compatibility_background;
                        if (white_monitor) {
                            pixel[0] = pixel[1] = pixel[2] = color ? 255 : 0;
                        } else {
                            pixel[0] = !green_monitor && (color & 2) ? 255 : 0;
                            pixel[1] = (green_monitor ? color != 0 : (color & 4) != 0) ? 255 : 0;
                            pixel[2] = !green_monitor && (color & 1) ? 255 : 0;
                        }
                    }
                }
            }
            return;
        }
        auto* priority = graphics.has_text_priority() ? graphics_priority.data() : nullptr;
        const bool expanded = graphics.uses_expanded_palette(text.expanded_palette);
        const auto text_palette = expanded ? graphics.expanded_text_palette() : TextPalette{};
        const bool composite = graphics.render(pixels, priority, expanded, from_y, to_y);
        render_text(text.text, font, pixels, text.origin, text.pcg, text.short_font, text.columns,
            text.vertical_scroll, (text.mode & 0x10) != 0, text.display, text.mode, text.blink,
            composite, composite ? priority : nullptr, expanded ? &text_palette : nullptr, from_y, to_y);
    }

    static constexpr unsigned audio_prebuffer_ms = 120;
    static constexpr unsigned max_audio_queue_ms = 300;
    static constexpr unsigned max_frame_lag_ms = 200;
    const std::uint8_t* font;
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* texture = nullptr;
    SDL_AudioDeviceID audio_device = 0;
    SDL_AudioStream* audio_stream = nullptr;
    unsigned audio_bytes_per_second = 0;
    std::array<std::int16_t, 2048> audio_buffer{};
#ifdef __EMSCRIPTEN__
    bool web_profile = false;
    Uint64 profile_last_return = 0, profile_core = 0, profile_render = 0, profile_yield = 0, profile_frames = 0;
#endif
    unsigned frame_divisor = 0, frame_phase = 0;
    ExecutionRate execution_rate;
    Uint64 next_frame = 0;
    Uint64 fast_present_deadline = 0;
#ifdef __EMSCRIPTEN__
    Uint64 web_next_yield = 0;
#endif
    unsigned speed_percent = 100;
    bool tape_fast_load = false;
    bool realtime_locked = false;
    unsigned compatibility_display = 0;
    bool mouse_capture=false,mouse_toggle_key=false;
    int mouse_target_x=-1,mouse_target_y=-1;
    int mouse_dx=0,mouse_dy=0;unsigned mouse_buttons=0;
    bool menu_key_down = false;
    std::array<char, 80> menu_status{};
    std::vector<SDL_Point> menu_points;
    std::array<bool, 6> disk_activity{};
    unsigned z80_hz = 6000000;
    SdlKeyboard keyboard;
#ifdef __EMSCRIPTEN__
    SdlKeyboard web_keyboard;
#endif
    SdlJoysticks joysticks;
    const bool trace_break = std::getenv("MZ2500_TRACE_BREAK") != nullptr;
    const bool trace_algo = std::getenv("MZ2500_TRACE_ALGO") != nullptr;
    const bool trace_keyboard = std::getenv("MZ2500_TRACE_KEYBOARD") != nullptr;
    std::vector<std::uint8_t> rgb = std::vector<std::uint8_t>(text_width * text_height * 3);
    std::vector<std::uint8_t> raster_scratch = std::vector<std::uint8_t>(text_width * text_height * 3);
    std::vector<std::uint8_t> graphics_priority = std::vector<std::uint8_t>(text_width * text_height);
    unsigned raster_y = 0, raster_x = 0;
};



