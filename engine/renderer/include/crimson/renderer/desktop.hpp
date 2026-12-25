#pragma once

#include <memory>

#include "crimson/core/window.hpp"
#include "crimson/renderer/graphics_backend.hpp"
#include "crimson/renderer/surface.hpp"

namespace crimson
{
    // The types are qualified, as a member can't change the meaning of the name it is declared with
    struct OpenedWindow
    {
        std::unique_ptr<crimson::Window> Window;
        crimson::Surface Surface;
    };

    // Where windows are opened, with the one graphics backend that draws to all of them. It has to outlive the windows.
    class Desktop
    {
    public:
        virtual ~Desktop() = default;

        [[nodiscard]] virtual GraphicsBackend& Graphics() = 0;

        // Throws when it can't
        [[nodiscard]] virtual OpenedWindow OpenWindow(const WindowData& data) = 0;
    };
}
