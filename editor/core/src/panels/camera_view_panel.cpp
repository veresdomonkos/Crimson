#include "crimson/editor/panels/camera_view_panel.hpp"

#include <algorithm>

#include "crimson/editor/ui/bars.hpp"
#include "crimson/editor/ui/editor_theme.hpp"
#include "crimson/editor/ui/layout.hpp"
#include "crimson/editor/ui/widgets.hpp"

namespace crimson::editor
{
    namespace
    {
        struct Shape
        {
            const char* Name;
            std::optional<float> Ratio;
        };

        const Shape kShapes[] = { { "Free", {} }, { "16:9", 16.0f / 9.0f }, { "21:9", 21.0f / 9.0f }, { "4:3", 4.0f / 3.0f }, { "1:1", 1.0f } };

        constexpr float kShapeWidth = 112.0f;
    }

    void CameraViewPanel::Draw()
    {
        DrawBar();
        DrawPicture();
    }

    void CameraViewPanel::DrawBar()
    {
        const ui::Toolbar bar(ui::ToolbarKind::Tools);
        DrawTools(bar);

        const float shapeWidth = ui::theme::Scaled(kShapeWidth);
        const float extra = ExtraWidth();

        bar.Right(shapeWidth + (extra > 0.0f ? extra + ui::theme::Scaled(ui::theme::SpaceXS) : 0.0f));

        if (extra > 0.0f)
        {
            DrawExtra();
            bar.Gap();
        }

        const auto chosen = std::ranges::find(kShapes, m_ratio, &Shape::Ratio);
        ui::NextItemWidth(shapeWidth);

        if (const ui::Combo combo("##Shape", chosen->Name); combo)
        {
            for (const Shape& shape : kShapes)
            {
                if (ui::ListRow(shape.Name, { .Text = shape.Name, .Selected = shape.Ratio == m_ratio }).Clicked)
                    m_ratio = shape.Ratio;
            }
        }
    }

    void CameraViewPanel::DrawPicture()
    {
        const glm::vec2 available = ui::Available();
        const float aspect = m_ratio.value_or(available.x / std::max(available.y, 1.0f));
        SetAspect(aspect);

        // Before the picture is added to the frame, so it is drawn at its new size at once, as after maximizing the window
        if (IsVisible() && available.x >= 1.0f && available.y >= 1.0f)
        {
            const glm::vec2 size = available.x / available.y > aspect ? glm::vec2(available.y * aspect, available.y)
                                                                      : glm::vec2(available.x, available.x / aspect);

            m_target.FitTo(glm::max(glm::uvec2(size), glm::uvec2(1)));
            OnResized(m_target.Aspect());
        }

        SetTexture(m_target.GetTexture());
        ViewportPanel::Draw();
    }
}
