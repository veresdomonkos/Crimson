#pragma once
#include <functional>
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

    // Calls line with each line the text wraps to at the width in the current font, and returns how many there are, at least one
    int ForWrappedLines(std::string_view text, float width, const std::function<void(const char* begin, const char* end)>& line);

    // Draws a name in the current font, centered in the width, in up to `lines` lines. It breaks after a space, '_' or '-'
    // where it can, and the last line ends in "..." where there is more.
    void DrawWrappedName(ImDrawList* drawList, ImVec2 at, float width, float lineHeight, int lines, std::string_view text, ImU32 color);
}
