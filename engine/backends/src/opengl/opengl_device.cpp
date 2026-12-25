#include "opengl_device.hpp"

#include <stdexcept>
#include <string>
#include <utility>

#include "crimson/core/log.hpp"
#include <glad/glad.h>

namespace crimson::opengl
{
    OpenGLDevice::OpenGLDevice(std::unique_ptr<OpenGLContext> context)
        : m_context(std::move(context))
    {
        m_context->MakeCurrent();

        if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(m_context->GetLoader())))
        {
            throw std::runtime_error("Failed to load OpenGL.");
        }

        const auto describe = [](GLenum name)
        {
            const auto* text = reinterpret_cast<const char*>(glGetString(name));
            return std::string(text ? text : "unknown");
        };

        LOG_INFO("[OpenGL Device] {}, {}", describe(GL_RENDERER), describe(GL_VERSION));

        if (GLVersion.major < 4 || (GLVersion.major == 4 && GLVersion.minor < 5))
            throw std::runtime_error("OpenGL 4.5 is required, the driver has " + describe(GL_VERSION));

        glClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE);
    }
}
