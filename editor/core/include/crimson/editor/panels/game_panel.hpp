#pragma once
#include <crimson/core/events.hpp>

#include "crimson/editor/frame_stats.hpp"
#include "crimson/editor/panels/camera_view_panel.hpp"
#include "crimson/editor/project_session.hpp"

namespace crimson::editor
{
    // The game through the scene's main camera, also while it doesn't run, with the frame's numbers over it. A click into
    // the picture gives the running game the input, and Shift+Esc gives it back.
    class GamePanel final : public CameraViewPanel
    {
    public:
        GamePanel(ViewTarget& target, const ProjectSession& session, const FrameStats& stats);

        // Of the picture's sides, or 0 for the shape of the space there is. One that isn't offered is left as it is.
        [[nodiscard]] float Ratio() const { return m_ratio.value_or(0.0f); }
        void SetRatio(float ratio);

        [[nodiscard]] bool HasInput() const { return m_hasInput && IsOpen(); } // a closed panel isn't drawn, which would drop it

        // True for what the UI mustn't get, as the game has the input
        bool TakeEvent(WindowEvent& event);
    protected:
        void Draw() override;
        void OnImageDrawn(glm::vec2 position, glm::vec2 size) override;
        void DrawHeadControls(const ui::Rect& room) override;

        // A panel that was closed starts without it
        void OnOpened() override { m_hasInput = false; }
    private:
        void DrawStats(glm::vec2 position, glm::vec2 size);
    private:
        const ProjectSession& m_session;
        const FrameStats& m_stats;

        std::optional<float> m_ratio = 16.0f / 9.0f;

        bool m_hasInput = false;
        bool m_showStats = true;
        bool m_moreStats = false;
    };
}
