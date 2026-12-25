#pragma once
#include <memory>

#include "crimson/renderer/graphics_device.hpp"
#include "opengl_context.hpp"

namespace crimson::opengl
{
    class OpenGLDevice : public GraphicsDevice
    {
    public:
        explicit OpenGLDevice(std::unique_ptr<OpenGLContext> context);
        void WaitIdle() const override {}

        [[nodiscard]] OpenGLContext& GetContext() const { return *m_context; }
    private:
        std::unique_ptr<OpenGLContext> m_context;
    };
}
