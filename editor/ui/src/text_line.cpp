#include "text_line.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>

#include <imgui_internal.h>

namespace crimson::editor::ui
{
    ImVec4 LineClip(float right) { return ImVec4(-FLT_MAX, -FLT_MAX, right, FLT_MAX); }

    void DrawShortenedText(ImDrawList* drawList, ImVec2 at, float right, std::string_view text, ImU32 color)
    {
        if (text.empty())
            return;

        const char* begin = text.data();
        const char* end = begin + text.size();
        ImFont* font = ImGui::GetFont();
        const float size = ImGui::GetFontSize();
        right = std::max(right, at.x);
        const ImVec4 clip = LineClip(right);

        ImGui::LogRenderedText(&at, begin, end);

        if (ImGui::CalcTextSize(begin, end).x <= right - at.x)
        {
            drawList->AddText(font, size, at, color, begin, end, 0.0f, &clip);
            return;
        }

        const ImFontBaked* baked = ImGui::GetFontBaked();
        const float ellipsisWidth = const_cast<ImFontBaked*>(baked)->GetCharAdvance(font->EllipsisChar) * (size / baked->Size);

        const char* shownEnd = begin;
        const float shownWidth = font->CalcTextSizeA(size, std::max(right - ellipsisWidth - at.x, 1.0f), 0.0f, begin, end, &shownEnd).x;

        drawList->AddText(font, size, at, color, begin, shownEnd, 0.0f, &clip);
        font->RenderChar(drawList, size, ImVec2(std::trunc(at.x + shownWidth), std::trunc(at.y)), color, font->EllipsisChar, &clip);
    }

    void DrawWrappedName(ImDrawList* drawList, ImVec2 at, float width, float lineHeight, int lines, std::string_view text, ImU32 color)
    {
        ImFont* font = ImGui::GetFont();
        const float size = ImGui::GetFontSize();
        const float top = at.y + std::round((lineHeight - size) * 0.5f);
        const auto centered = [&](std::string_view line)
        {
            const float lineWidth = ImGui::CalcTextSize(line.data(), line.data() + line.size()).x;
            return std::round(at.x + std::max(0.0f, (width - lineWidth) * 0.5f));
        };

        for (int line = 0; line < lines && !text.empty(); ++line)
        {
            const float y = top + lineHeight * static_cast<float>(line);
            const char* end = text.data() + text.size();
            const char* fits = text.data();
            font->CalcTextSizeA(size, width, 0.0f, text.data(), end, &fits);

            if (fits == end || line + 1 == lines)
            {
                DrawShortenedText(drawList, ImVec2(fits == end ? centered(text) : at.x, y), at.x + width, text, color);
                return;
            }

            // A character wider than the line still takes one, or nothing would be left of the name
            size_t length = std::max<size_t>(fits - text.data(), 1);
            while (length < text.size() && (static_cast<unsigned char>(text[length]) & 0xC0) == 0x80)
                ++length;

            if (const size_t space = text.substr(0, length).find_last_of(" _-"); space != std::string_view::npos && space > 0)
                length = space + 1;

            const std::string_view shown = text.substr(0, length);
            drawList->AddText(ImVec2(centered(shown), y), color, shown.data(), shown.data() + shown.size());

            text.remove_prefix(length);
            text.remove_prefix(std::min(text.find_first_not_of(' '), text.size()));
        }
    }

    int ForWrappedLines(std::string_view text, float width, const std::function<void(const char* begin, const char* end)>& line)
    {
        const char* at = text.data();
        const char* end = at + text.size();
        int lines = 0;

        while (at < end)
        {
            const char* breakAt = ImGui::GetFont()->CalcWordWrapPosition(ImGui::GetFontSize(), at, end, width);
            if (breakAt == at && *at != '\n')
                ++breakAt;

            line(at, breakAt);
            ++lines;

            // The line break or the spaces it broke at
            at = breakAt;
            while (at < end && *at == ' ')
                ++at;

            if (at < end && *at == '\n')
                ++at;
        }

        return std::max(lines, 1);
    }

}
