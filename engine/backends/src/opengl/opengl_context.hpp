#pragma once

namespace crimson::opengl
{
    // An OpenGL context, on a small window of its own that is never shown, which other windows borrow it from
    class OpenGLContext
    {
    public:
        using Loader = void* (*)(const char* name); // glad takes a C function pointer

        virtual ~OpenGLContext() = default;

        virtual void MakeCurrent() = 0; // on its own window
        [[nodiscard]] virtual Loader GetLoader() const = 0;
    };
}
