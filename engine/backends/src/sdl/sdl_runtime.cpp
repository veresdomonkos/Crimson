#include "sdl_runtime.hpp"

#include <format>
#include <stdexcept>

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>

namespace crimson::sdl
{
    SDLRuntime::SDLRuntime()
    {
        // Before each start, as SDL_Quit forgets them
        SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");   // the monitor would never turn off otherwise
        SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");  // the click that focuses a window would be lost
        SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");        // Ctrl+C in the terminal would only be an event
        SDL_SetHint(SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR, "0"); // the whole desktop would lose its effects otherwise

        // A keypad key is what it types or does. Shortcuts work on a layout without Latin letters, and with the digits of a
        // French one, which are typed with Shift. The last two are SDL's default.
        SDL_SetHint(SDL_HINT_KEYCODE_OPTIONS, "hide_numpad,french_numbers,latin_letters");

        if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD))
            throw std::runtime_error(std::format("SDL can't start: {}", SDL_GetError()));
    }

    SDLRuntime::~SDLRuntime()
    {
        SDL_Quit();
    }
}
