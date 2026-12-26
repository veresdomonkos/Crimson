#include <SDL3/SDL_init.h>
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
        CHECK(window.Width() == 900);
        CHECK(window.Height() == 600);

        // No monitor is this big, so the window could never be moved fully onto one
        window.SetMinimumSize(100000, 100000);
        CHECK(window.Width() < 100000);
        CHECK(window.Height() < 100000);

        window.SetMinimumSize(0, 0);
        window.SetSize(300, 200);
        CHECK(window.Width() == 300);
        CHECK(window.Height() == 200);
    }

    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}
