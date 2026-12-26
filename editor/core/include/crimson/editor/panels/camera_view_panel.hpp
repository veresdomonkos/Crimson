#pragma once
#include <optional>

#include "crimson/editor/panels/viewport_panel.hpp"
#include "crimson/editor/view_target.hpp"

namespace crimson::editor::ui
{
    class Toolbar;
}

namespace crimson::editor
{
    // A view of the scene under a bar with the picture's shape. The picture's size follows the panel's.
    class CameraViewPanel : public ViewportPanel
    {
    public:
        // Of the picture's sides, or 0 for the shape of the space there is. One that isn't offered is left as it is.
        [[nodiscard]] float Ratio() const { return m_ratio.value_or(0.0f); }
        void SetRatio(float ratio);
    protected:
        // The ratio is of the picture's sides, or none for the shape of the space there is
        CameraViewPanel(ui::PanelInfo info, ViewTarget& target, std::optional<float> ratio)
            : ViewportPanel(std::move(info), target.GetTexture(), target.Aspect()), m_target(target), m_ratio(ratio) {}

        void Draw() override;

        void DrawBar();
        void DrawPicture();

        // What the bar has left of the shape
        virtual void DrawTools(const ui::Toolbar& bar) {}

        // What it has right of them, just before the shape, and the room that takes
        [[nodiscard]] virtual float ExtraWidth() const { return 0.0f; }
        virtual void DrawExtra() {}

        // Called after the target got a size for this frame's picture
        virtual void OnResized(float aspect) {}
    private:
        ViewTarget& m_target;
        std::optional<float> m_ratio;
    };
}
