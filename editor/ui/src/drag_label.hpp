#pragma once
#include <string>
#include <string_view>

#include "crimson/editor/ui/editor_theme.hpp"

// What the host does for a drag each frame, which panels have no business with
namespace crimson::editor::ui::drag_drop
{
    // Escape lets go of what is dragged, and nothing is dropped
    void CancelOnEscape();

    // The label at the pointer, over everything, faded where letting go drops nothing
    void DrawLabel();

    // The label for this frame of a drag the layer does itself, which has no payload, such as of a list's entry
    void Label(std::string_view label, std::string_view icon, Color iconColor);

    // Scrolls the window being drawn when the mouse is at its top or bottom edge, for what is dragged by the layer itself
    void ScrollAtWindowEdges();
}
