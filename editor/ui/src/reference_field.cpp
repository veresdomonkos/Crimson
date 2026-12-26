#include "crimson/editor/ui/reference_field.hpp"

#include <algorithm>
#include <cmath>

#include <imgui.h>
#include <imgui_internal.h>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/painter.hpp"
#include "crimson/editor/ui/property_fields.hpp"
#include "crimson/editor/ui/widgets.hpp"
#include "imgui_convert.hpp"
#include "placement.hpp"
#include "surface.hpp"

namespace crimson::editor::ui
{
    ReferenceFrame::ReferenceFrame(std::string_view id)
        : m_owner(IdOf(id))
    {
        // One frame holds the icon, the name and the picker button, which is drawn over its right end. The frame is the
        // drop target, so its highlight covers all of it.
        PlaceItem();

        const float height = ImGui::GetFrameHeight();
        ImGui::SetNextItemAllowOverlap();
        const bool clicked = ImGui::InvisibleButton(std::string(id).c_str(), ImVec2(std::max(ImGui::CalcItemWidth(), height * 2.0f), height));

        m_bounds = item::Bounds();
        m_nameRight = m_bounds.Max.x - height;

        const bool overName = input::MousePosition().x < m_nameRight;
        m_hovered = item::Hovered() && overName;
        m_clicked = (clicked || item::ClickedWhileDisabled()) && overName;

        props::ResetTarget();
    }

    // At the text's place in the frame, cut off at the right
    static void DrawName(float x, float right, float y, const std::string& text, Color color)
    {
        const char* end = text.data() + text.size();
        const ImVec2 size = ImGui::CalcTextSize(text.data(), end);

        ImGui::PushStyleColor(ImGuiCol_Text, ToImVec4(color));
        ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), ImVec2(x, y), ImVec2(std::max(right, x), y + size.y), std::max(right, x),
            text.data(), end, &size);
        ImGui::PopStyleColor();
    }

    bool ReferenceFrame::Draw(const ReferenceLook& look) const
    {
        const float height = m_bounds.Size().y;

        if (m_hovered && !look.Tooltip.empty())
            Tooltip(look.Tooltip);

        // The frame was added before what it is drawn with, and its hover counts only over the name
        ItemState state = LastItemState();
        state.Hovered = m_hovered && state.Enabled;
        state.Focused = look.Picking;
        const SurfaceText ink = DrawSurface(m_bounds, Surface::Field, state);

        Painter painter;

        // Icons are as big as the text, in a box of that size at the middle of their square
        const float iconSize = ImGui::GetFontSize();
        const auto drawIcon = [&](float left, const char* icon, Color color)
        {
            const glm::vec2 center(left + height * 0.5f, m_bounds.Min.y + height * 0.5f);
            painter.Icon(Rect{ center - glm::vec2(iconSize * 0.5f), center + glm::vec2(iconSize * 0.5f) }, icon, color);
        };

        // The picker button, a square at the right end whose icon is centered by what it draws
        const Rect button{ glm::vec2(m_nameRight, m_bounds.Min.y), m_bounds.Max };
        bool picked = false;

        ImGui::SetCursorScreenPos(ToImVec2(button.Min));
        {
            const IdScope scope(static_cast<int>(m_owner));
            picked = ImGui::InvisibleButton("##Pick", ImVec2(height, height));
        }

        DrawSurface(button, Surface::FieldButton, LastItemState());
        drawIcon(m_nameRight, icons::kPicker, theme::Text);

        if (look.Picture)
        {
            const float inset = std::round(ImGui::GetStyle().FramePadding.y * 0.5f);
            const float side = height - inset * 2.0f;
            painter.Image(look.Picture, Rect{ m_bounds.Min + glm::vec2(inset), m_bounds.Min + glm::vec2(inset + side) });
        }
        else
        {
            drawIcon(m_bounds.Min.x, look.Icon, look.IconColor);
        }

        // Grey is for what can't be changed, so an empty field or an engine asset is plain text
        const Color textColor = look.Missing ? theme::Warning : ink.Text;

        const float x = m_bounds.Min.x + height;
        const float y = m_bounds.Min.y + ImGui::GetStyle().FramePadding.y;
        DrawName(x, m_nameRight, y, look.Text, textColor);

        if (!look.Context.empty())
            DrawName(x + ImGui::CalcTextSize(look.Text.c_str()).x + ImGui::GetStyle().ItemInnerSpacing.x, m_nameRight, y, look.Context, ink.Muted);

        return picked;
    }
}
