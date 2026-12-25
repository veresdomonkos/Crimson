#include "sdl_opengl_context.hpp"

namespace crimson::sdl
{
    SDLOpenGLContext::SDLOpenGLContext()
    {
        // For every GL window opened from now on, as the context only draws to windows with the same pixel format
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 5);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);

        m_window.reset(SDL_CreateWindow("Crimson OpenGL", 1, 1, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN));
        if (!m_window)
            Fail("Can't open a window for OpenGL");

        m_context.reset(SDL_GL_CreateContext(m_window.get()));
        if (!m_context)
            Fail("Can't make an OpenGL 4.5 context");
    }

    void SDLOpenGLContext::MakeCurrent()
    {
        Expect(SDL_GL_MakeCurrent(m_window.get(), m_context.get()), "Can't use the OpenGL context");
    }

    opengl::OpenGLContext::Loader SDLOpenGLContext::GetLoader() const
    {
        return reinterpret_cast<Loader>(SDL_GL_GetProcAddress);
    }
}
