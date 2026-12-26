#include "surface.hpp"

#include <algorithm>

#include <imgui_internal.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "imgui_convert.hpp"
#include "look.hpp"

namespace crimson::editor::ui
{
    ItemState LastItemState(bool selected)
    {
        const ImGuiLastItemData& item = ImGui::GetCurrentContext()->LastItemData;

        ItemState state{ .Selected = selected, .Enabled = (item.ItemFlags & ImGuiItemFlags_Disabled) == 0 };
        if (item.ID == 0 || !state.Enabled)
            return state;

        state.Hovered = ImGui::IsItemHovered();
        state.Held = state.Hovered && ImGui::IsItemActive();
        return state;
    }

    ItemState NextItemState(ImGuiID id)
    {
        const ImGuiContext& context = *ImGui::GetCurrentContext();

        ItemState state{ .Enabled = (context.CurrentItemFlags & ImGuiItemFlags_Disabled) == 0 };
        state.Focused = context.ActiveId == id;
        if (!state.Enabled)
            return state;

        // While something else is dragged, what the pointer passes over stays as it is
        state.Hovered = context.HoveredIdPreviousFrame == id && (context.ActiveId == 0 || context.ActiveId == id);
        state.Held = state.Hovered && context.ActiveId == id;
        return state;
    }

    std::optional<Color> SurfaceFill(Surface surface, const ItemState& state)
    {
        const bool hovered = state.Enabled && state.Hovered;
        const bool held = state.Enabled && state.Held;

        switch (surface)
        {
            case Surface::Row:
                if (state.Selected) return look::Selection;
                if (hovered) return look::Hover;
                return std::nullopt;

            case Surface::MenuLine:
                if (state.Selected) return look::Selection;
                if (hovered) return look::Pressed;
                return std::nullopt;

            case Surface::Field:
                return hovered ? look::FieldHover : look::FrameBackground;

            case Surface::FieldButton:
                if (hovered) return look::FieldButtonHover;
                return std::nullopt;

            case Surface::Check:
                return hovered || held ? look::Pressed : look::FrameBackground;

            case Surface::Button:
                if (state.Selected) return look::Selection;
                if (held) return look::Pressed;
                return hovered ? look::FieldHover : look::FrameBackground;

            case Surface::MainButton:
                return hovered && !held ? look::MainButtonHover : look::MainButton;

            case Surface::DialogButton:
                return hovered && !held ? look::DialogButtonHover : look::FieldHover;

            case Surface::KeyCap:
                if (state.Selected) return look::Selection;
                return hovered ? look::KeyCapHover : look::KeyCap;

            case Surface::Cell:
                return hovered ? look::Pressed : look::FrameBackground;

            case Surface::Tool:
                if (state.Selected) return look::Selection;
                if (held) return look::Pressed;
                if (hovered) return look::Hover;
                return std::nullopt;

            case Surface::RowButton:
                if (held) return look::Pressed;
                if (hovered) return look::Hover;
                return std::nullopt;

            case Surface::Tile:
                if (state.Selected) return look::Selection;
                if (hovered) return look::Hover;
                return std::nullopt;

            case Surface::SourceTile:
                if (state.Selected) return look::Selection;
                return hovered ? look::PartHover : look::SourceTile;

            case Surface::Part:
                if (state.Selected) return look::Selection;
                if (hovered) return look::PartHover;
                return std::nullopt;
        }

        return std::nullopt;
    }

    SurfaceText DrawSurface(const Rect& rect, Surface surface, const ItemState& state)
    {
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        float rounding = theme::Scaled(look::Radius);
        ImDrawFlags corners = ImDrawFlags_None;
        if (surface == Surface::Row)
            rounding = 0.0f;
        else if (surface == Surface::Tool)
            rounding = theme::Scaled(look::ToolRadius);
        else if (surface == Surface::FieldButton)
            corners = ImDrawFlags_RoundCornersRight;

        const std::optional<Color> fill = SurfaceFill(surface, state);
        if (fill)
            drawList->AddRectFilled(ToImVec2(rect.Min), ToImVec2(rect.Max), ToImU32(*fill), rounding, corners);

        // A check box has a frame at rest, as its grey alone barely shows where it is
        if (surface == Surface::Check)
            drawList->AddRect(ToImVec2(rect.Min), ToImVec2(rect.Max), ToImU32(look::CheckBorder), rounding, corners, theme::Scaled(theme::BorderSize));

        if (state.Focused && surface == Surface::Field)
            drawList->AddRect(ToImVec2(rect.Min), ToImVec2(rect.Max), ToImU32(look::Focus), rounding, corners, theme::Scaled(theme::BorderSize));

        const bool lit = state.Enabled && (state.Hovered || state.Held) && !state.Selected && surface != Surface::Row && surface != Surface::Tile && surface != Surface::SourceTile;
        const Color text = state.Selected || surface == Surface::MainButton ? theme::TextOnAccent : theme::Text;

        return { .Text = text, .Muted = lit ? look::MutedOnLit : theme::TextMuted };
    }

    // Layers that each reach less far, so they add up towards the window
    static void DrawShadow(ImDrawList& drawList, const ImVec2& min, const ImVec2& max, float radius)
    {
        const float spread = theme::Scaled(look::PopupShadowSpread);
        const float down = theme::Scaled(look::PopupShadowOffset);

        for (int layer = 0; layer < look::PopupShadowLayers; ++layer)
        {
            const float grow = spread - 2.0f * spread * static_cast<float>(layer) / static_cast<float>(look::PopupShadowLayers - 1);
            drawList.AddRectFilled(ImVec2(min.x - grow, min.y + down - grow), ImVec2(max.x + grow, max.y + down + grow),
                ToImU32(look::PopupShadowLayer), std::max(0.0f, radius + grow));
        }
    }

    void DrawOutsideShadow(const Rect& window)
    {
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const ImVec2 screen = ImGui::GetMainViewport()->Size;
        const ImVec2 min = ToImVec2(window.Min);
        const ImVec2 max = ToImVec2(window.Max);

        // Around the window, and not over it
        const ImRect around[] = { { 0.0f, 0.0f, screen.x, min.y }, { 0.0f, max.y, screen.x, screen.y },
                                  { 0.0f, min.y, min.x, max.y }, { max.x, min.y, screen.x, max.y } };

        for (const ImRect& part : around)
        {
            drawList->PushClipRect(part.Min, part.Max, false);
            DrawShadow(*drawList, min, max, 0.0f);
            drawList->PopClipRect();
        }
    }

    void DrawFloatingFrame(const Rect& window, Color background)
    {
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const float radius = theme::Scaled(look::DialogRadius);
        const ImVec2 min = ToImVec2(window.Min);
        const ImVec2 max = ToImVec2(window.Max);

        drawList->PushClipRectFullScreen();
        DrawShadow(*drawList, min, max, radius);
        drawList->AddRectFilled(min, max, ToImU32(background), radius);
        drawList->AddRect(min, max, ToImU32(look::PopupBorder), radius, ImDrawFlags_None, theme::Scaled(theme::BorderSize));
        drawList->PopClipRect();
    }
}
