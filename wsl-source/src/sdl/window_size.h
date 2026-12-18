#pragma once
#include <SDL.h>
#include <algorithm>
#include <array>

namespace window_size {
constexpr std::array<int, 4> halves{2, 3, 4, 6};
constexpr int fullscreen = 4;

inline int current(SDL_Window* window, int width, int height)
{
    if (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) return fullscreen;
    int w, h;
    SDL_GetWindowSize(window, &w, &h);
    for (int i = 0; i < fullscreen; ++i)
        if (w == width * halves[i] / 2 && h == height * halves[i] / 2) return i;
    return -1;
}

inline bool apply(SDL_Window* window, int choice, int width, int height)
{
    const bool full = SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN;
    if (choice == fullscreen)
        return SDL_SetWindowFullscreen(window, full ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP) == 0;
    if (full && SDL_SetWindowFullscreen(window, 0) < 0) return false;
    if (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) SDL_RestoreWindow(window);

    int w = width * halves.at(choice) / 2, h = height * halves.at(choice) / 2;
    SDL_Rect area{};
    const bool bounded = SDL_GetDisplayUsableBounds(SDL_GetWindowDisplayIndex(window), &area) == 0;
    if (bounded) {
        int top = 0, left = 0, bottom = 0, right = 0;
        SDL_GetWindowBordersSize(window, &top, &left, &bottom, &right);
        area.x += left;
        area.y += top;
        area.w -= left + right;
        area.h -= top + bottom;
        // Keep the entire logical frame, including the menu and status bars, accessible.
        const double fit = std::min({1.0, double(area.w) / w, double(area.h) / h});
        w = std::max(1, int(w * fit));
        h = std::max(1, int(h * fit));
    }
    SDL_SetWindowSize(window, w, h);
    if (bounded) SDL_SetWindowPosition(window, area.x + (area.w-w)/2, area.y + (area.h-h)/2);
    return true;
}
}
