#define SDL_MAIN_HANDLED
#include "sdl/text_feed.h"
#include <stdexcept>

static void check(bool ok) {
    if (!ok) throw std::runtime_error("Text feed mismatch");
}

int main() {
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
