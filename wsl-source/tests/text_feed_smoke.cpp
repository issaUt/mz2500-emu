#define SDL_MAIN_HANDLED
#include "sdl/text_feed.h"
#include <stdexcept>

static void check(bool ok) {
    if (!ok) throw std::runtime_error("Text feed mismatch");
}

int main() {
    SdlKeyboard keyboard;
#ifndef _WIN32
    keyboard.enable_wslg_workarounds(false);
#endif
    SDL_Event kana{};
    kana.type = SDL_KEYDOWN;
    kana.key.keysym.scancode = SDL_SCANCODE_INTERNATIONAL2;
    kana.key.timestamp = 100;
    keyboard.handle(kana);
    check(keyboard.read(0x1b) == 0xf7);
    // Missing release must not prevent a later press marked as a repeat.
    for (int i = 0; i < 4; ++i) keyboard.begin_frame();
    check(keyboard.read(0x1b) == 0xff);
    kana.key.repeat = 1;
    kana.key.timestamp = 160;
    keyboard.handle(kana);
    check(keyboard.read(0x1b) == 0xff);
    kana.key.timestamp = 500;
    keyboard.handle(kana);
    check(keyboard.read(0x1b) == 0xf7);
    kana.type = SDL_WINDOWEVENT;
    kana.window.event = SDL_WINDOWEVENT_FOCUS_LOST;
    keyboard.handle(kana);
    check(keyboard.read(0x1b) == 0xff);

    TextFeed feed;
    check(feed.start("abc\x80") && !feed.active());
    check(feed.start(std::string(TextFeed::limit+1, 'x')) && !feed.active());
    check(!feed.start("\xef\xbb\xbf" "aA\r\n1\r\n"));
    check(feed.size() == 5);
    for (int i=0; i<20; ++i) feed.frame(true);
    check(feed.position() == 0);
    feed.frame(false);
    check(feed.read(0x14) == 0xfd && feed.read(0x1b) == 0xff);
    for (int i=0; i<4; ++i) feed.frame(false);
    check(feed.read(0x14) == 0xfd && feed.read(0x1b) == 0xfb);
    check(feed.start("b") != nullptr);
    feed.cancel();
    check(feed.read(0x0f) == 0xff && !feed.active());
    for (int c=32; c<127; ++c) {
        feed.slow = c % 2;
        check(!feed.start(std::string(1, char(c))));
        for (int i=0; i<7; ++i) feed.frame(false);
        check(feed.read(0x0f) != 0xff);
        for (int i=0; i<4; ++i) feed.frame(false);
        check(!feed.active() && feed.read(0x0f) == 0xff);
    }
}
