// The one place that chooses between the graphics APIs

#include <vulkan/vulkan.h>

#include "crimson/backends/display.hpp"
#include "glfw/glfw_window.hpp"
#include "vulkan/vulkan_device.hpp"
#include "vulkan/vulkan_resource_manager.hpp"
#include "vulkan/vulkan_renderer.hpp"
#include "crimson/renderer/graphics_api.hpp"

#include "opengl/opengl_device.hpp"
#include "opengl/opengl_resource_manager.hpp"
#include "opengl/opengl_renderer.hpp"

namespace crimson
{
    static GraphicsBackend CreateVulkanBackend(Window& window, WindowGraphics& graphics)
    {
        GraphicsBackend backend;

        auto device = std::make_unique<vulkan::VulkanDevice>(window, graphics);
        auto resourceManager = std::make_unique<vulkan::VulkanResourceManager>(*device);
        auto renderer = std::make_unique<vulkan::VulkanRenderer>(*device, *resourceManager);

        backend.Device = std::move(device);
        backend.GPUResources = std::move(resourceManager);
        backend.Renderer = std::move(renderer);

        return backend;
    }

    static GraphicsBackend CreateOpenGLBackend(WindowGraphics& graphics)
    {
        GraphicsBackend backend;

        auto device = std::make_unique<opengl::OpenGLDevice>(graphics);
        auto resourceManager = std::make_unique<opengl::OpenGLResourceManager>();
        auto renderer = std::make_unique<opengl::OpenGLRenderer>(*device, *resourceManager);

        backend.Device = std::move(device);
        backend.GPUResources = std::move(resourceManager);
        backend.Renderer = std::move(renderer);

        return backend;
    }

    backends::Display backends::OpenDisplay(GraphicsApi api, WindowData data)
    {
        // The window is local until the backend is made, so it is destroyed on unwind if the backend throws
        Unique<glfw::GLFWWindow> window = glfw::GLFWWindow::Open(api, std::move(data));

        std::unique_ptr<GraphicsBackend> graphics;
        switch (api)
        {
            case GraphicsApi::Vulkan: graphics = std::make_unique<GraphicsBackend>(CreateVulkanBackend(*window, *window)); break;
            case GraphicsApi::OpenGL: graphics = std::make_unique<GraphicsBackend>(CreateOpenGLBackend(*window)); break;
        }

        return Display{ std::move(window), std::move(graphics) };
    }
}
