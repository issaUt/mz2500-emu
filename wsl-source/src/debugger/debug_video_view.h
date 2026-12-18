#pragma once

#include <SDL.h>
#include <algorithm>
#include <array>
#include <string>
#include <vector>
#include "sdl/sdl_menu_font.h"
#include "sdl/sdl_terminal.h"

class DebugVideoView {
public:
    enum class Kind { Pcg, Graphics, Text };

    ~DebugVideoView() { close(); }

    bool open(const char* title)
    {
        if (window) { SDL_RaiseWindow(window); return true; }
        window = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
            640, 400, SDL_WINDOW_RESIZABLE);
        if (window) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
        if (renderer) texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB24, SDL_TEXTUREACCESS_STREAMING, 640, 400);
        if (texture && SDL_RenderSetLogicalSize(renderer, 640, 400) == 0) return true;
        close();
        return false;
    }

    bool handle(const SDL_Event& event, Kind kind)
    {
        if (!window) return false;
        const auto id = SDL_GetWindowID(window);
        if (event.type == SDL_WINDOWEVENT && event.window.windowID == id) {
            if (event.window.event == SDL_WINDOWEVENT_CLOSE) close();
            return true;
        }
        if ((event.type == SDL_MOUSEBUTTONUP || event.type == SDL_MOUSEBUTTONDOWN) && event.button.windowID == id) {
            if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT && layout == 2)
                select_page(event.button.x, event.button.y);
            return true;
        }
        if ((event.type != SDL_KEYDOWN && event.type != SDL_KEYUP) || event.key.windowID != id) return false;
        if (event.type == SDL_KEYDOWN && !event.key.repeat) {
            switch (event.key.keysym.sym) {
            case SDLK_ESCAPE: if (dropdown >= 0) dropdown = -1; else close(); break;
            case SDLK_m: if (kind == Kind::Pcg) mono = !mono; break;
            case SDLK_p:
                if (kind == Kind::Text || (kind == Kind::Graphics && plane == -2)) {
                    if (page_count > 1) {
                        auto& selected = pages[(event.key.keysym.mod & KMOD_SHIFT) != 0];
                        selected = (selected + 1) % page_count;
                    }
                } else if (kind == Kind::Graphics && plane >= 0) page ^= 1;
                break;
            case SDLK_w: if (kind == Kind::Graphics) wide = !wide; break;
            case SDLK_0: if (kind == Kind::Graphics) plane = -1; break;
            case SDLK_5: if (kind == Kind::Graphics) plane = -2; break;
            case SDLK_1: case SDLK_2: case SDLK_3: case SDLK_4:
                if (kind == Kind::Graphics) plane = event.key.keysym.sym - SDLK_1;
                break;
            default: break;
            }
        }
        return true;
    }

    void paint_pcg(const std::uint8_t* pcg, const TextPalette* palette)
    {
        if (!texture) return;
        SDL_SetWindowTitle(window, mono ? "PCG - Monochrome 1024 | M: mode" : "PCG - 8 colours 256 | M: mode");
        std::fill(rgb.begin(), rgb.end(), 24);
        const unsigned columns = mono ? 32 : 16, scale = mono ? 1 : 2;
        for (unsigned code = 0; code < columns * columns; ++code) {
            const unsigned x0 = 160 + (code % columns) * 10 * scale;
            const unsigned y0 = 40 + (code / columns) * 10 * scale;
            for (unsigned y = 0; y < 8; ++y) {
                const unsigned row = (code & 255) * 8 + y;
                for (unsigned x = 0; x < 8; ++x) {
                    const unsigned bit = 0x80 >> x;
                    std::array<bool, 3> colour{};
                    if (mono) colour.fill((pcg[(code >> 8) * pcg_bank_size + row] & bit) != 0);
                    else {
                        constexpr std::array<unsigned, 3> rgb_banks{2, 3, 1};
                        for (unsigned component = 0; component < colour.size(); ++component)
                            colour[component] = (pcg[rgb_banks[component] * pcg_bank_size + row] & bit) != 0;
                    }
                    const unsigned index = (colour[1] << 2) | (colour[0] << 1) | colour[2];
                    for (unsigned dy = 0; dy < scale; ++dy) for (unsigned dx = 0; dx < scale; ++dx) {
                        const unsigned px = x0 + x * scale + dx, py = y0 + y * scale + dy;
                        if (!mono && palette)
                            std::copy((*palette)[index].begin(), (*palette)[index].end(), rgb.data() + (py * 640 + px) * 3);
                        else put(px, py, colour);
                    }
                }
            }
        }
        present();
    }

    template<class DrawPage>
    void paint_pages(const char* title, unsigned count, DrawPage draw, const char* hint = nullptr)
    {
        if (!texture) return;
        page_count = std::max(1u, count);
        const unsigned panels = count > 1 ? 2 : 1;
        set_layout(panels);
        std::string label = title;
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        for (unsigned side = 0; side < panels; ++side) {
            if (pages[side] >= page_count) pages[side] = side % page_count;
            label += (side ? " / Page " : " - Page ") + std::to_string(pages[side]);
            std::fill(rgb.begin(), rgb.end(), 0);
            draw(rgb.data(), pages[side]);
            const SDL_Rect dest{int(side * 640), panels == 2 ? selector_height : 0, 640, 400};
            SDL_UpdateTexture(texture, nullptr, rgb.data(), 640 * 3);
            SDL_RenderCopy(renderer, texture, nullptr, &dest);
            SDL_RenderFlush(renderer);
        }
        if (panels == 2) {
            draw_selector(0, 0, pages[0], true);
            draw_selector(1, 0, pages[1], true);
            if (dropdown >= 0)
                for (unsigned i = 0; i < page_count; ++i)
                    draw_selector(unsigned(dropdown), int(i + 1), i, false);
        }
        if (hint) label += hint;
        SDL_SetWindowTitle(window, label.c_str());
        SDL_RenderPresent(renderer);
    }

    void paint_vram(const GraphicsFrame& graphics, bool expanded_palette, SdlTerminal& terminal, const RasterText& text)
    {
        if (!texture) return;
        const bool compatibility = (text.compatibility_mode & 2) != 0;
        if (plane == -2 && !compatibility) {
            paint_pages("GVRAM", graphics.debug_page_count(),
                [&](auto* pixels, unsigned selected) { graphics.debug_render_page(pixels, selected, expanded_palette); },
                " | 0: CRTC  1-4: raw plane  5: pages");
            return;
        }
        std::fill(rgb.begin(), rgb.end(), 0);
        if (plane < 0) {
            SDL_SetWindowTitle(window, "GVRAM - CRTC output | 1-4: raw plane  5: pages");
            if (compatibility) terminal.debug_compatibility_screen(rgb.data(), text, graphics, false);
            else graphics.render(rgb.data(), nullptr, expanded_palette);
        } else {
            const unsigned width = wide ? 640 : 320;
            const unsigned scale = 640 / width;
            const std::string title = "GVRAM - Plane " + std::to_string(plane + 1) + " / bank " +
                std::to_string(page) + " / " + std::to_string(width) + "px | 0: CRTC  5: pages  P: bank  W: width";
            SDL_SetWindowTitle(window, title.c_str());
            if (!page || graphics.debug_expanded()) {
                for (unsigned y = 0; y < 200; ++y) for (unsigned x = 0; x < width; ++x) {
                    const auto byte = graphics.compatibility_byte(plane, page * 0x4000 + y * (width / 8) + x / 8);
                    const bool bit = (byte & (0x80 >> (x & 7))) != 0;
                    for (unsigned dx = 0; dx < scale; ++dx) {
                        put(x * scale + dx, y * 2, {bit, bit, bit});
                        put(x * scale + dx, y * 2 + 1, {bit, bit, bit});
                    }
                }
            }
        }
        present();
    }

private:
    static constexpr int selector_height = 26;
    static constexpr int selector_width = 112;
    int dropdown = -1;

    void select_page(int x, int y)
    {
        const int side = x / 640;
        if (x >= 0 && side < 2 && x % 640 < selector_width && y >= 0) {
            const int row = y / selector_height;
            if (row == 0) {
                dropdown = dropdown == side ? -1 : side;
                return;
            }
            if (dropdown == side && unsigned(row) <= page_count) pages[side] = unsigned(row - 1);
        }
        dropdown = -1;
    }
    void draw_selector(unsigned side, int row, unsigned selected, bool heading)
    {
        const SDL_Rect rect{int(side * 640), row * selector_height, selector_width, selector_height};
        SDL_SetRenderDrawColor(renderer, 36, 48, 63, 255);
        SDL_RenderFillRect(renderer, &rect);
        SDL_SetRenderDrawColor(renderer, 105, 124, 145, 255);
        SDL_RenderDrawRect(renderer, &rect);
        SDL_SetRenderDrawColor(renderer, 230, 240, 248, 255);
        const auto text = "Page " + std::to_string(selected) + (heading ? "  v" : "");
        int x = rect.x + 8;
        for (unsigned char ch : text) {
            const auto* glyph = std::find_if(std::begin(menu_glyphs), std::end(menu_glyphs),
                [ch](const MenuGlyph& g) { return g.code == ch; });
            if (glyph == std::end(menu_glyphs)) continue;
            for (unsigned y = 0; y < 16; ++y)
                for (unsigned col = 0; col < glyph->width; ++col)
                    if (glyph->rows[y] & (1u << col))
                        SDL_RenderDrawPoint(renderer, x + int(col), rect.y + 5 + int(y));
            x += glyph->width;
        }
    }
    void put(unsigned x, unsigned y, const std::array<bool, 3>& colour)
    {
        auto* pixel = rgb.data() + (y * 640 + x) * 3;
        for (unsigned i = 0; i < colour.size(); ++i) pixel[i] = colour[i] ? 255 : 0;
    }
    void set_layout(unsigned panels)
    {
        if (layout == panels) return;
        layout = panels;
        dropdown = -1;
        SDL_RenderSetLogicalSize(renderer, 640 * panels, panels == 2 ? 400 + selector_height : 400);
    }
    void present()
    {
        set_layout(1);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_UpdateTexture(texture, nullptr, rgb.data(), 640 * 3);
        SDL_RenderClear(renderer);
        SDL_RenderCopy(renderer, texture, nullptr, nullptr);
        SDL_RenderPresent(renderer);
    }
    void close()
    {
        SDL_DestroyTexture(texture);
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        texture = nullptr;
        renderer = nullptr;
        window = nullptr;
        layout = 1;
        dropdown = -1;
    }

    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* texture = nullptr;
    std::vector<std::uint8_t> rgb = std::vector<std::uint8_t>(640 * 400 * 3);
    bool mono = false, wide = true;
    unsigned page = 0;
    unsigned layout = 1, page_count = 1;
    std::array<unsigned, 2> pages{0, 1};
    int plane = -2;
};
