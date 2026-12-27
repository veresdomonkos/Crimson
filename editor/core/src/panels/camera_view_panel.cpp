#include "crimson/editor/panels/camera_view_panel.hpp"

#include <algorithm>

#include "crimson/editor/ui/layout.hpp"

namespace crimson::editor
{
    void CameraViewPanel::DrawPicture(std::optional<float> ratio)
    {
        const glm::vec2 available = ui::Available();
        const float aspect = ratio.value_or(available.x / std::max(available.y, 1.0f));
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
