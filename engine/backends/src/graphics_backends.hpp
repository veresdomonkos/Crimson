#pragma once

#include <memory>

#include "crimson/renderer/graphics_api.hpp"
#include "crimson/renderer/graphics_backend.hpp"
#include "window_graphics.hpp"

namespace crimson
{
    // The backend that draws to the window, which was opened for the same API. It throws when it can't start.
    [[nodiscard]] std::unique_ptr<GraphicsBackend> MakeGraphicsBackend(GraphicsApi api, WindowGraphics& window);
}
