#pragma once
#include <functional>
#include <string_view>
#include <vector>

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

    // The lines a name is shown in, `lines` at most. A line ends after a space, '_' or '-' or before a capital where that
    // leaves it at least half full, and else at the last letter that fits. A last line that is too long keeps both its
    // start and its end, with "..." between them, as the end tells names apart.
    [[nodiscard]] std::vector<std::string> WrapName(std::string_view text, float width, int lines,
                                                    const std::function<float(std::string_view)>& measure);

    // Draws a name in the current font, centered in the width, in the lines of WrapName
    void DrawWrappedName(ImDrawList* drawList, ImVec2 at, float width, float lineHeight, int lines, std::string_view text, ImU32 color);
}
