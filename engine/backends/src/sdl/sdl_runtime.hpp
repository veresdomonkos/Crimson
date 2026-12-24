#pragma once

namespace crimson::sdl
{
    // SDL runs for as long as this lives. The desktop and every window share one, so the last of them ends it.
    class SDLRuntime
    {
    public:
        // Throws when SDL can't start
        SDLRuntime();
        ~SDLRuntime();

        SDLRuntime(const SDLRuntime&) = delete;
        SDLRuntime& operator=(const SDLRuntime&) = delete;
    };
}
