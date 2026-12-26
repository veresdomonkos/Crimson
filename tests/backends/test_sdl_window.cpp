#include <cmath>
#include <cstddef>
#include <span>
#include <vector>

#include <SDL3/SDL_init.h>
#include <SDL3/SDL_video.h>
#include <catch2/catch_test_macros.hpp>

#include "sdl/sdl_window.hpp"

using namespace crimson;

TEST_CASE("A window doesn't get smaller than its minimum, and the minimum fits the monitor", "[sdl][window]")
{
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
        SKIP("There is no desktop to open a window on");

    {
        sdl::SDLHiddenWindow window({ "Minimum", 1200, 800 });

        window.SetMinimumSize(900, 600);
        window.SetSize(100, 100);
        // X11 applies a new size later, even to a hidden window
        SDL_SyncWindow(window.Get());
        CHECK(window.Width() == 900);
        CHECK(window.Height() == 600);

        // No monitor is this big, so the window could never be moved fully onto one
        window.SetMinimumSize(100000, 100000);
        SDL_SyncWindow(window.Get());
        CHECK(window.Width() < 100000);
        CHECK(window.Height() < 100000);

        window.SetMinimumSize(0, 0);
        window.SetSize(300, 200);
        SDL_SyncWindow(window.Get());
        CHECK(window.Width() == 300);
        CHECK(window.Height() == 200);

        // Too big for any monitor, so it shrinks and keeps its shape
        window.FitToScreen(160000, 90000);
        SDL_SyncWindow(window.Get());
        CHECK(window.Width() < 160000);
        CHECK(std::abs(static_cast<float>(window.Width()) / static_cast<float>(window.Height()) - 16.0f / 9.0f) < 0.01f);
    }

    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

TEST_CASE("A window takes an icon in several sizes", "[sdl][window]")
{
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
        SKIP("There is no desktop to open a window on");

    {
        sdl::SDLHiddenWindow window({ "Icon", 200, 200 });

        const std::vector<std::byte> pixels(32 * 32 * 4);
        const WindowIcon sizes[] = { { 32, 32, pixels }, { 16, 16, std::span(pixels).first(16 * 16 * 4) } };
        window.SetIcon(sizes);
        window.SetIcon({});
    }

    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}
