#include "menu_lines.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>

#include <imgui_internal.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/menus.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"
#include "placement.hpp"

namespace crimson::editor::ui
{
    namespace
    {
        // Where a line is, taken before ImGui's item moves the cursor on
        struct Place
        {
            ImDrawList* DrawList;
            ImVec2 Start; // the line's top left
            float Width;
            float Height;
            float WindowStart; // of the window's content, which is what its width is measured from
        };

        Place NextLine()
        {
            const ImGuiWindow* window = ImGui::GetCurrentWindow();
            const float height = std::round(theme::Scaled(look::MenuLineHeight));
            const ImVec2 cursor = ImGui::GetCursorScreenPos();

            // As ImGui grows an item by half the spacing on each side
            return { window->DrawList, ImVec2(cursor.x, cursor.y - std::floor((height - ImGui::GetFontSize()) * 0.5f)),
                     ImGui::GetContentRegionAvail().x, height, cursor.x };
        }

        // ImGui's item draws nothing, and reaches to the next line
        void PushHiddenItem(float height)
        {
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, height - ImGui::GetFontSize()));
            ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32_BLACK_TRANS);
            ImGui::PushStyleColor(ImGuiCol_HeaderHovered, IM_COL32_BLACK_TRANS);
            ImGui::PushStyleColor(ImGuiCol_HeaderActive, IM_COL32_BLACK_TRANS);
            ImGui::PushStyleColor(ImGuiCol_NavCursor, IM_COL32_BLACK_TRANS);
            ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32_BLACK_TRANS);
        }

        void PopHiddenItem()
        {
            ImGui::PopStyleColor(5);
            ImGui::PopStyleVar();
        }

        // Draws over the item just submitted, and asks for the width the line needs
        void DrawLine(const Place& place, const MenuLine& line, bool submenu, bool lit, ImGuiWindow& window)
        {
            const float padding = theme::Scaled(look::MenuLinePadding);
            const float gap = theme::Scaled(look::MenuLineGap);
            const float iconWidth = theme::Scaled(look::MenuIconWidth);
            const float textTop = place.Start.y + std::floor((place.Height - ImGui::GetFontSize()) * 0.5f);
            const ImVec2 end(place.Start.x + place.Width, place.Start.y + place.Height);
            ImDrawList* drawList = place.DrawList;

            if (lit)
                drawList->AddRectFilled(place.Start, end, ToImU32(look::Pressed), theme::Scaled(look::Radius));

            ImGui::BeginDisabled(!line.Enabled);

            const auto color = [](Color value) { return ImGui::GetColorU32(ToImVec4(value)); };
            float x = place.Start.x + padding;

            if (line.Ticked)
            {
                if (*line.Ticked)
                    drawList->AddText(ImVec2(x, textTop), color(look::Tick), icons::kTick);

                x += theme::Scaled(look::MenuTickWidth) + gap;
            }

            if (line.Icon)
            {
                drawList->AddText(ImVec2(x, textTop), color(line.Icon->Color.value_or(look::Icon)), line.Icon->Icon);
                x += iconWidth + gap;
            }

            // What follows ## is only the item's id. Added to the line's own window, and to what ImGui logs.
            const std::string label(line.Label);
            const char* const shown = ImGui::FindRenderedTextEnd(label.c_str());
            const ImVec2 textAt(x, textTop);

            drawList->AddText(textAt, color(theme::Text), label.c_str(), shown);
            ImGui::LogRenderedText(&textAt, label.c_str(), shown);

            float needed = x + ImGui::CalcTextSize(label.c_str(), shown).x + padding - place.WindowStart;

            if (submenu)
            {
                drawList->AddText(ImVec2(end.x - padding - iconWidth, textTop), color(look::Icon), icons::kChevronRight);
                needed += gap + iconWidth;
            }

            if (!line.Shortcut.empty())
            {
                const std::string shortcut(line.Shortcut);

                // On the label's baseline, though smaller
                const float ascent = ImGui::GetFontBaked()->Ascent;
                ImGui::PushFont(nullptr, theme::FontSmall);
                const ImVec2 size = ImGui::CalcTextSize(shortcut.c_str());
                drawList->AddText(ImVec2(end.x - padding - size.x, textTop + std::round(ascent - ImGui::GetFontBaked()->Ascent)),
                    color(theme::TextMuted), shortcut.c_str());
                ImGui::PopFont();

                needed += theme::Scaled(look::MenuShortcutGap) + size.x;
            }

            ImGui::EndDisabled();

            window.DC.CursorMaxPos.x = std::max(window.DC.CursorMaxPos.x, place.WindowStart + needed);
        }

        // Under the pointer, or where the arrow keys are
        bool IsLit()
        {
            const ImGuiContext& g = *ImGui::GetCurrentContext();
            return ImGui::IsItemHovered() || (g.NavCursorVisible && g.NavId == g.LastItemData.ID && !(g.LastItemData.ItemFlags & ImGuiItemFlags_Disabled));
        }
    }

    bool DrawMenuLine(const MenuLine& line)
    {
        const Place place = NextLine();
        const std::string id = "##" + std::string(line.Label);
        ImGuiWindow& window = *ImGui::GetCurrentWindow();

        PushHiddenItem(place.Height);
        const bool picked = ImGui::MenuItem(id.c_str(), nullptr, false, line.Enabled);
        PopHiddenItem();

        DrawLine(place, line, false, IsLit(), window);
        return picked;
    }

    bool BeginSubmenuLine(std::string_view label, const std::optional<MenuIcon>& icon)
    {
        const Place place = NextLine();
        const std::string id = "##" + std::string(label);
        ImGuiWindow& window = *ImGui::GetCurrentWindow();

        PushMenuWindowStyle();
        PushHiddenItem(place.Height);
        const bool open = ImGui::BeginMenu(id.c_str());
        PopHiddenItem();
        PopMenuWindowStyle();

        // The last item is this line also while the submenu's window is the current one
        DrawLine(place, { .Label = label, .Icon = icon }, true, open || IsLit(), window);
        return open;
    }

    void MenuSeparator()
    {
        PlaceItem();

        const float around = theme::Scaled(look::MenuSeparatorSpace);
        const float line = theme::Scaled(theme::BorderSize);
        const float below = std::floor((std::round(theme::Scaled(look::MenuLineHeight)) - ImGui::GetFontSize()) * 0.5f);
        const float inset = theme::Scaled(look::MenuSeparatorInset);

        const ImVec2 cursor = ImGui::GetCursorScreenPos();
        const float top = cursor.y - below + around;

        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(cursor.x + inset, top),
            ImVec2(cursor.x + ImGui::GetContentRegionAvail().x - inset, top + line), ToImU32(look::Pressed));

        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
        ImGui::Dummy(ImVec2(0.0f, around * 2.0f + line));
        ImGui::PopStyleVar();
    }

    void PushMenuWindowStyle()
    {
        // The border is inside the window, so it is part of the padding
        const float border = theme::Scaled(theme::BorderSize);
        const float padding = theme::Scaled(look::PopupPadding) + border;
        const float half = std::floor((std::round(theme::Scaled(look::MenuLineHeight)) - ImGui::GetFontSize()) * 0.5f);

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(padding, padding + half));
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, theme::Scaled(look::PopupRadius));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, ImVec2(theme::Scaled(look::SubmenuOverlap), ImGui::GetStyle().ItemInnerSpacing.y));
        ImGui::PushStyleColor(ImGuiCol_Border, ToImVec4(look::PopupBorder));
        ImGui::SetNextWindowSizeConstraints(ImVec2(theme::Scaled(look::MenuMinWidth), 0.0f), ImVec2(FLT_MAX, FLT_MAX));
    }

    void PopMenuWindowStyle()
    {
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(3);
    }
}
