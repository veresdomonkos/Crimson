#pragma once
#include <optional>

#include "crimson/editor/panels/viewport_panel.hpp"
#include "crimson/editor/view_target.hpp"

namespace crimson::editor
{
    // A view of the scene, whose picture's size follows the panel's
    class CameraViewPanel : public ViewportPanel
    {
    protected:
        CameraViewPanel(ui::PanelInfo info, ViewTarget& target)
            : ViewportPanel(std::move(info), target.GetTexture(), target.Aspect()), m_target(target) {}

        void Draw() override { DrawPicture(std::nullopt); }

        // The ratio is of the picture's sides, or none for the shape of the space there is
        void DrawPicture(std::optional<float> ratio);

        // Called after the target got a size for this frame's picture
        virtual void OnResized(float aspect) {}
    private:
        ViewTarget& m_target;
    };
}
