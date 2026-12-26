#include "top_line.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <iterator>
#include <string>

#include <imgui_internal.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"
#include "surface.hpp"
#include "text_line.hpp"

namespace crimson::editor::ui
{
    void DrawLogo(glm::vec2 position, float size, float alpha)
    {
        // The faces of a hexagon around a C, in a square of 100
        static constexpr ImVec2 kFaces[std::size(look::Logo)][4] = {
            { { 50, 4 }, { 90, 27 }, { 69, 39 }, { 50, 28 } },
            { { 50, 4 }, { 50, 28 }, { 31, 39 }, { 10, 27 } },
            { { 10, 27 }, { 31, 39 }, { 31, 61 }, { 10, 73 } },
            { { 10, 73 }, { 31, 61 }, { 50, 72 }, { 50, 96 } },
            { { 50, 96 }, { 50, 72 }, { 69, 61 }, { 90, 73 } }
        };

        const float scale = theme::Scaled(size) / 100.0f;
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        for (size_t face = 0; face < std::size(kFaces); ++face)
        {
            ImVec2 points[4];
            for (int i = 0; i < 4; ++i)
                points[i] = ImVec2(position.x + kFaces[face][i].x * scale, position.y + kFaces[face][i].y * scale);

            drawList->AddConvexPolyFilled(points, 4, ToImU32({ look::Logo[face].R, look::Logo[face].G, look::Logo[face].B, alpha }));
        }
    }

    bool BeginBarMenu(const char* name)
    {
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        // The background goes behind the name, which ImGui draws first
        drawList->ChannelsSplit(2);
        drawList->ChannelsSetCurrent(1);

        // ImGui gives a name of the bar a highlight as big as its text and the item spacing around it
        const float spacing = theme::Scaled(look::MenuBarPadding);
        const float tall = theme::Scaled(look::MenuBarHeight) - ImGui::GetFontSize();

        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(spacing, tall));
        ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32_BLACK_TRANS);
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, IM_COL32_BLACK_TRANS);
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, IM_COL32_BLACK_TRANS);
        const bool open = ImGui::BeginMenu(name);
        ImGui::PopStyleColor(3);
        ImGui::PopStyleVar();

        drawList->ChannelsSetCurrent(0);

        if (open || ImGui::IsItemHovered())
            drawList->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), ToImU32(look::Hover), theme::Scaled(look::Radius));

        drawList->ChannelsMerge();

        return open;
    }

    // An icon and a number for the errors and one for the warnings, pressed as one
    static void DrawProblems(const StatusLine& status, float height)
    {
        ImFont* font = ImGui::GetFont();
        const float textSize = ImGui::GetFontSize();
        const float iconSize = theme::Scaled(look::StatusIconSize);
        const float padding = theme::Scaled(look::StatusCountPadding);
        const float gap = theme::Scaled(look::StatusIconGap);
        const float apart = theme::Scaled(look::StatusCountGap);

        const struct
        {
            const char* Icon;
            Color IconColor;
            std::string Number;
        } counts[] = {
            { icons::kError, theme::Error, std::to_string(status.Errors) },
            { icons::kWarning, theme::Warning, std::to_string(status.Warnings) }
        };

        const auto iconWidth = [&](const char* icon) { return font->CalcTextSizeA(iconSize, FLT_MAX, 0.0f, icon).x; };

        float width = padding * 2.0f + apart;
        for (const auto& count : counts)
            width += iconWidth(count.Icon) + gap + ImGui::CalcTextSize(count.Number.c_str()).x;

        const float boxHeight = theme::Scaled(look::StatusCountHeight);

        ImGui::SetCursorPosY(std::round((height - boxHeight) * 0.5f));
        const bool pressed = ImGui::InvisibleButton("##Problems", ImVec2(width, boxHeight));

        const Rect box{ FromImVec2(ImGui::GetItemRectMin()), FromImVec2(ImGui::GetItemRectMax()) };
        DrawSurface(box, Surface::Tool, LastItemState());
        ImGui::SetItemTooltip("Open the Console");

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImVec2 at(box.Min.x + padding, std::round((box.Min.y + box.Max.y - textSize) * 0.5f));

        for (const auto& count : counts)
        {
            drawList->AddText(font, iconSize, at, ToImU32(count.IconColor), count.Icon);
            at.x += iconWidth(count.Icon) + gap;
            drawList->AddText(at, ToImU32(theme::TextMuted), count.Number.c_str());
            at.x += ImGui::CalcTextSize(count.Number.c_str()).x + apart;
        }

        if (pressed && status.ShowProblems)
            status.ShowProblems();
    }

    void DrawStatus(const StatusLine& status, float height)
    {
        ImGui::PushFont(nullptr, theme::FontSmall);
        ImGui::PushStyleColor(ImGuiCol_Text, ToImVec4(theme::TextMuted));

        const float padding = theme::Scaled(look::StatusPadding);
        const float textTop = std::round((height - ImGui::GetFontSize()) * 0.5f);
        const float infoStart = ImGui::GetWindowWidth() - padding - ImGui::CalcTextSize(status.Info.c_str()).x;

        // Where the counts' background starts, whose padding is part of the gap to the message
        float counts = padding - theme::Scaled(look::StatusCountPadding);

        if (!status.Message.empty())
        {
            // Its first line, cut off before what is at the right
            const std::string line = status.Message.substr(0, status.Message.find('\n'));
            const ImVec2 size = ImGui::CalcTextSize(line.c_str());
            const float shown = std::min(size.x, std::max(infoStart - theme::Scaled(look::StatusGap) * 4.0f - padding, 0.0f));

            ImGui::SetCursorPos(ImVec2(padding, textTop));

            const ImVec2 start = ImGui::GetCursorScreenPos();
            DrawShortenedText(ImGui::GetWindowDrawList(), start, start.x + shown, line, ImGui::GetColorU32(ImGuiCol_Text));
            ImGui::Dummy(ImVec2(shown, size.y));

            if (shown < size.x)
                ImGui::SetItemTooltip("%s", line.c_str());

            counts = padding + shown + theme::Scaled(look::StatusGap - look::StatusCountPadding);
        }

        if (status.Errors > 0 || status.Warnings > 0)
        {
            ImGui::SetCursorPosX(counts);
            DrawProblems(status, height);
        }

        ImGui::SetCursorPos(ImVec2(infoStart, textTop));
        ImGui::TextUnformatted(status.Info.c_str());

        ImGui::PopStyleColor();
        ImGui::PopFont();
    }
}
