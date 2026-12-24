// viewport_panel.cpp
#include "crimson/editor/panels/viewport_panel.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/painter.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    void ViewportPanel::Draw()
    {
        const glm::vec2 origin = ui::Cursor();
        const glm::vec2 avail = ui::Available();
        m_contentSize = avail;

        if (avail.x > 1.0f && avail.y > 1.0f)
        {
            ui::Painter painter;
            painter.FillRect(ui::Rect{ origin, origin + avail }, ui::theme::Backdrop);

            const glm::vec2 size = (avail.x / avail.y > m_aspect)
                ? glm::vec2(avail.y * m_aspect, avail.y)
                : glm::vec2(avail.x, avail.x / m_aspect);

            m_imageSize = size;

            const glm::vec2 position = origin + (avail - size) * 0.5f;
            m_imagePosition = position;

            ui::SetCursor(position);
            ui::Image(m_texture, size, true);

            OnImageDrawn(position, size);
        }
    }
}
