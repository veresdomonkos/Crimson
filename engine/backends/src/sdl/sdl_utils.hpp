#pragma once

#include <format>
#include <stdexcept>
#include <string_view>

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_video.h>

#include "crimson/core/log.hpp"

namespace crimson::sdl
{
    // Frees what SDL made, for unique_ptr
    struct Destroy
    {
        void operator()(SDL_Window* window) const { SDL_DestroyWindow(window); }
        void operator()(SDL_GLContext context) const { SDL_GL_DestroyContext(context); }
        void operator()(SDL_Cursor* cursor) const { SDL_DestroyCursor(cursor); }
    };

    [[noreturn]] inline void Fail(std::string_view what)
    {
        throw std::runtime_error(std::format("{}: {}", what, SDL_GetError()));
    }

    // Logs why a call that the window can go on without failed
    inline void Expect(bool succeeded, std::string_view what)
    {
        if (!succeeded)
            LOG_ERROR("[Window] {}: {}", what, SDL_GetError());
    }
}
