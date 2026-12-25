#pragma once

#include <memory>

#include "opengl/opengl_context.hpp"
#include "sdl_utils.hpp"

namespace crimson::sdl
{
    class SDLOpenGLContext final : public opengl::OpenGLContext
    {
    public:
        // Throws when there is no OpenGL 4.5
        SDLOpenGLContext();

        void MakeCurrent() override;
        [[nodiscard]] Loader GetLoader() const override;

        // For the windows, which borrow it
        [[nodiscard]] SDL_GLContext Get() const { return m_context.get(); }
    private:
        // Its own window, never shown, so that there is a context without any other
        std::unique_ptr<SDL_Window, Destroy> m_window;
        std::unique_ptr<SDL_GLContextState, Destroy> m_context;
    };
}
