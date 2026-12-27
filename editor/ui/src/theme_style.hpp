#pragma once
#include <imgui.h>

#include "crimson/editor/ui/editor_theme.hpp"

namespace crimson::editor::ui::theme
{
    // Sets the ImGui flags, fonts and colors. Call once, before the first ImGui frame. The scale is 1 for 100%.
    void Apply(float scale = 1.0f);

    // Sets the style again at another scale, between frames
    void SetScale(float scale);

    // The font of a weight, loaded by Apply
    [[nodiscard]] ImFont* FontOf(Font font);
}
