// The one place that chooses between the graphics APIs

#include "graphics_backends.hpp"

#include <utility>

#include "vulkan/vulkan_device.hpp"
#include "vulkan/vulkan_resource_manager.hpp"
#include "vulkan/vulkan_renderer.hpp"

#include "opengl/opengl_device.hpp"
#include "opengl/opengl_resource_manager.hpp"
#include "opengl/opengl_renderer.hpp"

namespace crimson
{
    static GraphicsBackend MakeVulkanBackend(WindowGraphics& window)
    {
        GraphicsBackend backend;

        auto device = std::make_unique<vulkan::VulkanDevice>(window);
        auto resourceManager = std::make_unique<vulkan::VulkanResourceManager>(*device);
        auto renderer = std::make_unique<vulkan::VulkanRenderer>(*device, *resourceManager);

        backend.Device = std::move(device);
        backend.GPUResources = std::move(resourceManager);
        backend.Renderer = std::move(renderer);

        return backend;
    }

    static GraphicsBackend MakeOpenGLBackend(WindowGraphics& window)
    {
        GraphicsBackend backend;

        auto device = std::make_unique<opengl::OpenGLDevice>(window);
        auto resourceManager = std::make_unique<opengl::OpenGLResourceManager>();
        auto renderer = std::make_unique<opengl::OpenGLRenderer>(*device, *resourceManager);

        backend.Device = std::move(device);
        backend.GPUResources = std::move(resourceManager);
        backend.Renderer = std::move(renderer);

        return backend;
    }

    std::unique_ptr<GraphicsBackend> MakeGraphicsBackend(GraphicsApi api, WindowGraphics& window)
    {
        switch (api)
        {
            case GraphicsApi::Vulkan: return std::make_unique<GraphicsBackend>(MakeVulkanBackend(window));
            case GraphicsApi::OpenGL: return std::make_unique<GraphicsBackend>(MakeOpenGLBackend(window));
        }

        return nullptr;
    }
}
