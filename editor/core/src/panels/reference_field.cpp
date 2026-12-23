#include "crimson/editor/panels/reference_field.hpp"

#include <algorithm>
#include <cmath>

#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/icons.hpp"
#include "crimson/editor/ui/input.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/painter.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    ReferenceFrame::ReferenceFrame(std::string_view id, bool readOnly)
        : m_owner(ui::IdOf(id)), m_readOnly(readOnly)
    {
        // One frame holds the icon, the name and the picker button, which is drawn over its right end. The frame is the
        // drop target, so its highlight covers all of it.
        const float height = ui::FrameHeight();
        const bool clicked = ui::HitArea(id, glm::vec2(std::max(ui::ItemWidth(), height * 2.0f), height), true);

        m_bounds = ui::item::Bounds();
        m_nameRight = readOnly ? m_bounds.Max.x : m_bounds.Max.x - height;

        const bool overName = ui::input::MousePosition().x < m_nameRight;
        m_hovered = ui::item::Hovered() && overName;
        m_clicked = clicked && overName;
    }

    bool ReferenceFrame::Draw(const ReferenceLook& look) const
    {
        const float height = m_bounds.Size().y;
        const float rounding = ui::FrameRounding();

        if (m_hovered && !look.Tooltip.empty())
            ui::Tooltip(look.Tooltip, ui::TooltipDelay::None);

        ui::Painter painter;
        painter.FillRect(m_bounds, m_hovered ? ui::theme::Hover : ui::theme::FrameBackground, rounding);

        if (look.Picking)
            painter.StrokeRect(m_bounds, ui::theme::Accent, rounding, ui::theme::Scaled(ui::theme::BorderSize));

        // Icons are as big as the text, in a box of that size at the middle of their square
        const float iconSize = ui::FontSize();
        const auto drawIcon = [&](float left, const char* icon, ui::Color color)
        {
            const glm::vec2 center(left + height * 0.5f, m_bounds.Min.y + height * 0.5f);
            painter.Icon(ui::Rect{ center - glm::vec2(iconSize * 0.5f), center + glm::vec2(iconSize * 0.5f) }, icon, color);
        };

        bool picked = false;

        if (!m_readOnly)
        {
            // The picker button, a square at the right end whose icon is centered by what it draws
            const ui::Rect button{ glm::vec2(m_nameRight, m_bounds.Min.y), m_bounds.Max };

            ui::SetCursor(button.Min);
            {
                const ui::IdScope scope(static_cast<int>(m_owner));
                picked = ui::HitArea("##Pick", glm::vec2(height, height));
            }

            if (ui::item::Hovered())
                painter.FillRect(button, ui::item::Active() ? ui::theme::Pressed : ui::theme::Hover, rounding, ui::Corners::Right);

            drawIcon(m_nameRight, ui::icons::kPicker, ui::theme::Text);
        }

        if (look.Picture)
        {
            const float inset = std::round(ui::FramePadding().y * 0.5f);
            const float side = height - inset * 2.0f;
            painter.Image(look.Picture, ui::Rect{ m_bounds.Min + glm::vec2(inset), m_bounds.Min + glm::vec2(inset + side) });
        }
        else
        {
            drawIcon(m_bounds.Min.x, look.Icon, look.IconColor);
        }

        // Grey is for what can't be changed, so an empty field or an engine asset is plain text
        const ui::Color textColor = look.Missing ? ui::theme::Warning : m_readOnly ? ui::theme::TextMuted : ui::theme::Text;

        const ui::ClipScope clip(ui::Rect{ m_bounds.Min, glm::vec2(m_nameRight, m_bounds.Max.y) });
        const glm::vec2 textPosition(m_bounds.Min.x + height, m_bounds.Min.y + ui::FramePadding().y);
        painter.Text(textPosition, textColor, look.Text);

        if (!look.Context.empty())
            painter.Text(textPosition + glm::vec2(ui::TextSize(look.Text).x + ui::InnerSpacing().x, 0.0f), ui::theme::TextMuted, look.Context);

        return picked;
    }
}
