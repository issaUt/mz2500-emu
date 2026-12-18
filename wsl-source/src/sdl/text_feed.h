#pragma once
#include "sdl/sdl_keyboard.h"
#include <string>
#include <string_view>

// An independent keyboard keeps physical key releases separate from generated input.
class TextFeed {
    SdlKeyboard keys;
    std::string text;
    unsigned cursor = 0, delay = 0;
    SDL_Scancode held = SDL_SCANCODE_UNKNOWN;

    static SDL_Scancode key(char c, bool& shift) {
        shift = c >= 'A' && c <= 'Z';
        if (shift || (c >= 'a' && c <= 'z'))
            return SDL_Scancode(SDL_SCANCODE_A + c - (shift ? 'A' : 'a'));
        constexpr std::string_view plain = "1234567890-^\\@[;:],./ \t\n";
        constexpr std::string_view upper = "!\"#$%&'()0=~|\x60{+*}<>?";
        constexpr SDL_Scancode codes[] = {
            SDL_SCANCODE_1, SDL_SCANCODE_2, SDL_SCANCODE_3, SDL_SCANCODE_4, SDL_SCANCODE_5,
            SDL_SCANCODE_6, SDL_SCANCODE_7, SDL_SCANCODE_8, SDL_SCANCODE_9, SDL_SCANCODE_0,
            SDL_SCANCODE_MINUS, SDL_SCANCODE_EQUALS, SDL_SCANCODE_INTERNATIONAL3,
            SDL_SCANCODE_LEFTBRACKET, SDL_SCANCODE_RIGHTBRACKET, SDL_SCANCODE_SEMICOLON,
            SDL_SCANCODE_APOSTROPHE, SDL_SCANCODE_BACKSLASH, SDL_SCANCODE_COMMA,
            SDL_SCANCODE_PERIOD, SDL_SCANCODE_SLASH, SDL_SCANCODE_SPACE, SDL_SCANCODE_TAB, SDL_SCANCODE_RETURN
        };
        if (c == '_') { shift = true; return SDL_SCANCODE_INTERNATIONAL1; }
        auto i = plain.find(c);
        if (i == plain.npos) { shift = true; i = upper.find(c); }
        return i == plain.npos ? SDL_SCANCODE_UNKNOWN : codes[i];
    }
    void press(SDL_Scancode code, bool down) {
        SDL_Event e{};
        e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
        e.key.keysym.scancode = code;
        keys.handle(e);
    }
public:
    static constexpr unsigned limit = 65536;
    bool slow = false;
    bool active() const { return !text.empty(); }
    unsigned position() const { return cursor; }
    unsigned size() const { return unsigned(text.size()); }
    std::uint8_t read(unsigned column) const { return held ? keys.read(column) : 0xff; }
    void cancel() {
        keys = {};
        held = SDL_SCANCODE_UNKNOWN;
        cursor = delay = 0;
        text.clear();
    }
    const char* start(std::string_view data) {
        if (active()) return "Text input in progress. Esc to stop.";
        if (data.size() > limit) return "Text exceeds 64 KB.";
        if (data.substr(0,3) == "\xef\xbb\xbf") data.remove_prefix(3);
        if (data.empty()) return "Empty text.";
        std::string normalized;
        char previous = 0;
        for (char c : data) {
            if (c != '\n' || previous != '\r') {
                char ch = c == '\r' ? '\n' : c;
                bool shift;
                if (!ch || !key(ch, shift)) return "ASCII text only (TAB and line breaks OK).";
                normalized += ch;
            }
            previous = c;
        }
        text.swap(normalized);
        delay = 6;
        return nullptr;
    }
    void frame(bool modifiers) {
        if (!active()) return;
        if (delay) { --delay; return; }
        if (held) {
            press(held, false);
            press(SDL_SCANCODE_LSHIFT, false);
            // Leave extra time for the interpreter to store each line.
            delay = (held == SDL_SCANCODE_RETURN ? 16u : 2u) * (slow ? 2 : 1) - 1;
            held = SDL_SCANCODE_UNKNOWN;
            if (cursor == size()) cancel();
        } else if (!modifiers) {
            bool shift;
            held = key(text[cursor++], shift);
            if (shift) press(SDL_SCANCODE_LSHIFT, true);
            press(held, true);
            delay = slow ? 3 : 1;
        }
    }
};
