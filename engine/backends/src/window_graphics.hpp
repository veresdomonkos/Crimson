#pragma once

#include <vector>

#include "glm/vec2.hpp"

#include <vulkan/vulkan.h>

namespace crimson
{
    // What a graphics device needs from the window it draws to. The window implements it, so the devices
    // never call SDL.
    class WindowGraphics
    {
    public:
        virtual ~WindowGraphics() = default;

        // Vulkan: the instance extensions the window system needs, and the surface for the window, which throws when there is none
        [[nodiscard]] virtual std::vector<const char*> GetVulkanInstanceExtensions() const = 0;
        [[nodiscard]] virtual VkSurfaceKHR CreateVulkanSurface(VkInstance instance) const = 0;

        // OpenGL: the context of the window, its swap interval and buffer swap
        virtual void MakeContextCurrent() = 0;
        virtual void SetSwapInterval(int interval) = 0;
        virtual void SwapBuffers() = 0;

        // The size in pixels of what is drawn to, which follows the window as it is resized. Zero while the window is minimized,
        // as there is nothing to draw to then.
        [[nodiscard]] virtual glm::uvec2 GetFramebufferSize() const = 0;

        // Glad takes a C function pointer, so the interface hands one out rather than being one
        using GLLoader = void* (*)(const char* name);
        [[nodiscard]] virtual GLLoader GetGLLoader() const = 0;
    };
}
