#pragma once
#include <string_view>

#include <imgui.h>

namespace crimson::editor::ui
{
    // The fine clip of a line of text that ends at `right`. Only that side cuts, as accents and descenders reach past a
    // line that is as tall as its font size.
    ImVec4 LineClip(float right);

    // Draws one line at `at` in the current font, ending in "..." where it would pass `right`. In place of ImGui's
    // RenderTextEllipsis, which cuts at the line's top and bottom.
    void DrawShortenedText(ImDrawList* drawList, ImVec2 at, float right, std::string_view text, ImU32 color);
}
