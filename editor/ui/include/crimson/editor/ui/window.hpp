#pragma once
#include <string_view>

#include <glm/vec2.hpp>

#include "crimson/editor/ui/types.hpp"

namespace crimson::editor::ui
{
    enum class WindowKind
    {
        Normal,

        // Covers the whole of the editor's window, with nothing around it, and keeps no layout
        Fullscreen
    };

    // A window of its own, drawn while it lives
    class WindowScope
    {
    public:
        explicit WindowScope(std::string_view title, WindowKind kind = WindowKind::Normal);
        ~WindowScope();

        WindowScope(const WindowScope&) = delete;
        WindowScope& operator=(const WindowScope&) = delete;
    };

    // What the main menu leaves of the editor's window
    [[nodiscard]] Rect WorkArea();
}
