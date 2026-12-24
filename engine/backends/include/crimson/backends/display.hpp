#pragma once

#include <memory>

#include "crimson/core/window.hpp"
#include "crimson/renderer/graphics_backend.hpp"

namespace crimson::backends
{
    // A window and the graphics backend that draws to it. The types are qualified, as a member can't change the
    // meaning of the name it is declared with.
    struct Display
    {
        // Declared first so it is destroyed last: the backend needs the window while it is destroyed. The default
        // move assignment goes the other way and replaces the window first, so a live Display is never assigned
        // over; it is reset Graphics first.
        std::unique_ptr<crimson::Window> Window;
        std::unique_ptr<crimson::GraphicsBackend> Graphics;
    };
}
