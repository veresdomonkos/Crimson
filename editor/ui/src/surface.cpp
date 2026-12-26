#include "surface.hpp"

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
}
