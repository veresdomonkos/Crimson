#pragma once

#include <memory>

#include "crimson/renderer/graphics_device.hpp"
#include "crimson/renderer/graphics_api.hpp"
#include "crimson/renderer/renderer.hpp"
#include "crimson/renderer/resource_manager.hpp"

namespace crimson
{
    // What a window's graphics API gives it: made by backends::Desktop::OpenDisplay()
    struct GraphicsBackend
    {
        std::unique_ptr<GraphicsDevice> Device;
        std::unique_ptr<GpuResourceManager> GPUResources;
        std::unique_ptr<crimson::Renderer> Renderer;
    };
}
