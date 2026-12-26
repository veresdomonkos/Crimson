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
}
