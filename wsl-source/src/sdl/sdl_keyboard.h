#pragma once

#include <SDL.h>
#include <array>
#include <cstdint>

class SdlKeyboard {
public:
    void enable_wslg_workarounds(bool wayland)
    {
        pulse_kana = true;
        wslg_pause = wayland;
    }

    static bool is_algo(SDL_Scancode key)
    {
        return key == SDL_SCANCODE_GRAVE || key == SDL_SCANCODE_LANG5 || key == SDL_SCANCODE_F13;
    }

    void begin_frame()
    {
        if (break_frames) --break_frames;
        if (algo_frames) --algo_frames;
        if (kana_delay) --kana_delay;
        else if (kana_frames) --kana_frames;
    }

    void handle(const SDL_Event& event)
    {
        if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
            pressed.fill(false);
            break_frames = 0;
            algo_frames = 0;
            kana_frames = 0;
            kana_delay = 0;
            pause_step = 0;
        } else if (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP) {
            if (wslg_pause) handle_wslg_pause(event.key);
            const auto key = event.key.keysym.scancode;
            if (is_algo(key)) {
                // Keep the guest press short even if the host swallows a release.
                if (event.type == SDL_KEYDOWN && !event.key.repeat) {
#ifdef __EMSCRIPTEN__
                    // Leave time for the guest to scan the key after a browser frame yield.
                    algo_frames = 4;
#else
                    algo_frames = 2;
#endif
                }
                return;
            }
            if (pulse_kana && (key == SDL_SCANCODE_INTERNATIONAL2 ||
                key == SDL_SCANCODE_LANG3 || key == SDL_SCANCODE_LANG4)) {
                // Windows and WSLg can omit the release of the physical Kana key.
                if (event.type == SDL_KEYDOWN) {
                    // A missing key-up can mark subsequent JIS presses as repeats.
                    const bool send = !event.key.repeat || event.key.timestamp - last_kana_down >= 200;
                    last_kana_down = event.key.timestamp;
                    if (!send) return;
                    kana_shift_chord = pressed[SDL_SCANCODE_LSHIFT];
                    kana_delay = kana_shift_chord ? 2 : 0;
                    kana_frames = 4;
                }
                return;
            }
            if (key > SDL_SCANCODE_UNKNOWN && key < SDL_NUM_SCANCODES) {
                pressed[key] = event.type == SDL_KEYDOWN;
            }
            if (event.type == SDL_KEYDOWN && !event.key.repeat) {
                for (const auto scancode : matrix[3][7]) {
                    if (key == scancode) {
                        // Two 55.49 Hz frames cover at least one 50 Hz IOCS scan.
                        break_frames = 2;
                        break;
                    }
                }
            }
        }
    }

    std::uint8_t read(unsigned port_a) const
    {
        const unsigned column = port_a & 0x10 ? port_a & 0x0f : 0x0f;
        if (column != 0x0f) return read_column(column);
        std::uint8_t result = 0xff;
        for (unsigned i = 0; i < matrix.size(); ++i) result &= read_column(i);
        return result;
    }

private:
    void handle_wslg_pause(const SDL_KeyboardEvent& event)
    {
        // WSLg sends Pause as a burst of four events. Match the release
        // order and allow a few milliseconds for SDL's event timestamps.
        static constexpr std::array<SDL_Scancode, 4> keys{
            SDL_SCANCODE_LCTRL, SDL_SCANCODE_NUMLOCKCLEAR,
            SDL_SCANCODE_LCTRL, SDL_SCANCODE_NUMLOCKCLEAR
        };
        if (pause_step && !event.repeat && event.timestamp - pause_started <= 8 &&
            event.keysym.scancode == keys[pause_step] &&
            event.type == (pause_step < 2 ? SDL_KEYDOWN : SDL_KEYUP)) {
            if (++pause_step == keys.size()) {
                pause_step = 0;
                break_frames = 2;
            }
            return;
        }
        pause_step = !event.repeat && event.type == SDL_KEYDOWN &&
            event.keysym.scancode == SDL_SCANCODE_LCTRL ? 1 : 0;
        pause_started = event.timestamp;
    }

    using Key = std::array<SDL_Scancode, 4>;

    // MZ-2500 columns and active-low bits. The host punctuation positions
    // follow JIS, matching the layout expected by the guest ROM.
    static constexpr std::array<std::array<Key, 8>, 14> matrix{{
        {{{SDL_SCANCODE_F1}, {SDL_SCANCODE_F2}, {SDL_SCANCODE_F3}, {SDL_SCANCODE_F4},
          {SDL_SCANCODE_F5}, {SDL_SCANCODE_F6}, {SDL_SCANCODE_F7}, {SDL_SCANCODE_F8}}},
        {{{SDL_SCANCODE_F9}, {SDL_SCANCODE_F10}, {SDL_SCANCODE_KP_8}, {SDL_SCANCODE_KP_9},
          {SDL_SCANCODE_KP_COMMA, SDL_SCANCODE_SEPARATOR}, {SDL_SCANCODE_KP_PERIOD},
          {SDL_SCANCODE_KP_PLUS}, {SDL_SCANCODE_KP_MINUS}}},
        {{{SDL_SCANCODE_KP_0}, {SDL_SCANCODE_KP_1}, {SDL_SCANCODE_KP_2}, {SDL_SCANCODE_KP_3},
          {SDL_SCANCODE_KP_4}, {SDL_SCANCODE_KP_5}, {SDL_SCANCODE_KP_6}, {SDL_SCANCODE_KP_7}}},
        {{{SDL_SCANCODE_TAB}, {SDL_SCANCODE_SPACE}, {SDL_SCANCODE_RETURN, SDL_SCANCODE_KP_ENTER},
          {SDL_SCANCODE_UP}, {SDL_SCANCODE_DOWN}, {SDL_SCANCODE_LEFT}, {SDL_SCANCODE_RIGHT},
          {SDL_SCANCODE_PAUSE, SDL_SCANCODE_CANCEL, SDL_SCANCODE_F14, SDL_SCANCODE_END}}},
        {{{SDL_SCANCODE_SLASH}, {SDL_SCANCODE_A}, {SDL_SCANCODE_B}, {SDL_SCANCODE_C},
          {SDL_SCANCODE_D}, {SDL_SCANCODE_E}, {SDL_SCANCODE_F}, {SDL_SCANCODE_G}}},
        {{{SDL_SCANCODE_H}, {SDL_SCANCODE_I}, {SDL_SCANCODE_J}, {SDL_SCANCODE_K},
          {SDL_SCANCODE_L}, {SDL_SCANCODE_M}, {SDL_SCANCODE_N}, {SDL_SCANCODE_O}}},
        {{{SDL_SCANCODE_P}, {SDL_SCANCODE_Q}, {SDL_SCANCODE_R}, {SDL_SCANCODE_S},
          {SDL_SCANCODE_T}, {SDL_SCANCODE_U}, {SDL_SCANCODE_V}, {SDL_SCANCODE_W}}},
        {{{SDL_SCANCODE_X}, {SDL_SCANCODE_Y}, {SDL_SCANCODE_Z}, {SDL_SCANCODE_EQUALS},
          {SDL_SCANCODE_INTERNATIONAL3}, {SDL_SCANCODE_INTERNATIONAL1, SDL_SCANCODE_NONUSBACKSLASH},
          {SDL_SCANCODE_PERIOD}, {SDL_SCANCODE_COMMA}}},
        {{{SDL_SCANCODE_0}, {SDL_SCANCODE_1}, {SDL_SCANCODE_2}, {SDL_SCANCODE_3},
          {SDL_SCANCODE_4}, {SDL_SCANCODE_5}, {SDL_SCANCODE_6}, {SDL_SCANCODE_7}}},
        {{{SDL_SCANCODE_8}, {SDL_SCANCODE_9}, {SDL_SCANCODE_APOSTROPHE}, {SDL_SCANCODE_SEMICOLON},
          {SDL_SCANCODE_MINUS}, {SDL_SCANCODE_LEFTBRACKET}, {SDL_SCANCODE_RIGHTBRACKET}, {}}},
        {{{SDL_SCANCODE_BACKSLASH}, {SDL_SCANCODE_F12}, {SDL_SCANCODE_HOME, SDL_SCANCODE_CLEAR},
          {SDL_SCANCODE_DELETE}, {SDL_SCANCODE_BACKSPACE}, {SDL_SCANCODE_ESCAPE},
          {SDL_SCANCODE_KP_MULTIPLY}, {SDL_SCANCODE_KP_DIVIDE}}},
        {{{SDL_SCANCODE_LALT, SDL_SCANCODE_RALT}, {SDL_SCANCODE_CAPSLOCK},
          {SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT},
          {SDL_SCANCODE_INTERNATIONAL2, SDL_SCANCODE_LANG3, SDL_SCANCODE_LANG4},
          {SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL}, {}, {}, {}}},
        {{{SDL_SCANCODE_INTERNATIONAL5}, {SDL_SCANCODE_INTERNATIONAL4}, {}, {}, {}, {}, {}, {}}},
        {{{},
          {SDL_SCANCODE_F11, SDL_SCANCODE_HELP}, {}, {}, {}, {}, {}, {}}},
    }};

    std::uint8_t read_column(unsigned column) const
    {
        std::uint8_t result = 0xff;
        if (column < matrix.size()) {
            for (unsigned bit = 0; bit < matrix[column].size(); ++bit) {
                const auto& key = matrix[column][bit];
                for (const auto scancode : key) {
                    if (!pressed[scancode]) continue;
                    result &= ~(1u << bit);
                    break;
                }
            }
        }
        if (column == 3 && break_frames) result &= 0x7f;
        if (column == 11 && kana_frames) {
            if (!kana_delay) result &= 0xf7;
            // Let the guest observe Shift up before sending Kana alone.
            if (kana_shift_chord && !pressed[SDL_SCANCODE_RSHIFT]) result |= 0x04;
        }
        if (column == 13 && algo_frames) result &= 0xfe;
        return result;
    }

    std::array<bool, SDL_NUM_SCANCODES> pressed{};
    unsigned break_frames = 0;
    unsigned algo_frames = 0;
    unsigned kana_frames = 0;
    Uint32 last_kana_down = 0;
    unsigned kana_delay = 0;
    bool kana_shift_chord = false;
#if defined(_WIN32) && !defined(__EMSCRIPTEN__)
    bool pulse_kana = true;
#else
    bool pulse_kana = false;
#endif
    bool wslg_pause = false;
    unsigned pause_step = 0;
    Uint32 pause_started = 0;
};
