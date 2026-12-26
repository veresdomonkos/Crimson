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
#include "look.hpp"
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
        m_nameRight = m_bounds.Max.x - theme::Scaled(look::ReferenceButtonWidth);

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

    Rect ReferenceFrame::PickerAnchor() const
    {
        // The window itself, as the columns of a row are narrower
        const ImRect content = ImGui::GetCurrentWindow()->WorkRect;
        return { { content.Min.x, m_bounds.Min.y }, { content.Max.x, m_bounds.Max.y } };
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
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        const float radius = theme::Scaled(look::Radius);

        if (look.Missing)
            drawList->AddRect(ToImVec2(m_bounds.Min), ToImVec2(m_bounds.Max), ImGui::GetColorU32(ToImVec4(theme::Error)), radius);

        // Icons are as big as the text, in a box of that size
        const float iconSize = ImGui::GetFontSize();
        const auto drawIcon = [&](float centerX, const char* icon, Color color)
        {
            const glm::vec2 center(centerX, m_bounds.Min.y + height * 0.5f);
            painter.Icon(Rect{ center - glm::vec2(iconSize * 0.5f), center + glm::vec2(iconSize * 0.5f) }, icon, color);
        };

        // The picker button, at the right end
        const Rect button{ glm::vec2(m_nameRight, m_bounds.Min.y), m_bounds.Max };
        bool picked = false;

        ImGui::SetCursorScreenPos(ToImVec2(button.Min));
        {
            const IdScope scope(static_cast<int>(m_owner));
            picked = ImGui::InvisibleButton("##Pick", ToImVec2(button.Size()));
        }

        const ItemState pick = LastItemState();
        DrawSurface(button, Surface::FieldButton, pick);
        drawIcon(button.Center().x, icons::kPicker, pick.Hovered ? theme::TextOnAccent : look::ReferenceButtonIcon);

        // A small picture of what is named, or the icon of its kind, in the same room
        const float left = m_bounds.Min.x + theme::Scaled(look::ReferenceStart);
        const float side = std::round(theme::Scaled(look::ReferencePicture));

        if (look.Missing)
        {
            drawIcon(left + side * 0.5f, icons::kWarning, theme::Error);
        }
        else if (look.Picture)
        {
            const ImVec2 min(left, std::round(m_bounds.Min.y + (height - side) * 0.5f));
            drawList->AddImageRounded(ToImTextureID(look.Picture), min, ImVec2(min.x + side, min.y + side), ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f),
                ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 1.0f)), radius);
        }
        else
        {
            drawIcon(left + side * 0.5f, look.Icon, look.IconColor);
        }

        // An empty field is muted, and an engine asset, which can't be changed either, is plain text
        const Color textColor = look.Missing ? theme::Error : look.Empty ? ink.Muted : ink.Text;

        const float x = left + side + theme::Scaled(look::ReferenceGap);
        const float y = m_bounds.Min.y + ImGui::GetStyle().FramePadding.y;
        DrawName(x, m_nameRight, y, look.Text, textColor);

        if (!look.Context.empty())
            DrawName(x + ImGui::CalcTextSize(look.Text.c_str()).x + ImGui::GetStyle().ItemInnerSpacing.x, m_nameRight, y, look.Context, ink.Muted);

        return picked;
    }
}
