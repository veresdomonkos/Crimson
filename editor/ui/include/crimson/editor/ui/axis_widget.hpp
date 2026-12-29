#pragma once
#include <optional>
#include <string_view>

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include "crimson/editor/ui/types.hpp"

namespace crimson::editor::ui
{
    // What was clicked of the axes, if anything
    struct AxisClick
    {
        std::optional<glm::vec3> End; // its direction
        bool Cube = false;
    };

    // The world's axes as the view sees them, at the top right of the picture, with a button at both ends of each and a cube
    // in the middle, drawn in the view's projection. They take the mouse from the picture also when they aren't enabled.
    AxisClick AxisWidget(const Rect& picture, const glm::mat4& view, bool orthographic, bool enabled);

    // A text to click under them, true when it was. It takes the mouse as they do.
    bool AxisCaption(const Rect& picture, std::string_view text, bool enabled);
}
