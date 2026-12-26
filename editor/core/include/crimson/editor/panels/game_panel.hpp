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

        [[nodiscard]] bool HasInput() const { return m_hasInput && IsOpen(); } // a closed panel isn't drawn, which would drop it

        // True for what the UI mustn't get, as the game has the input
        bool TakeEvent(Event& event);
    protected:
        void Draw() override;
        void OnImageDrawn(glm::vec2 position, glm::vec2 size) override;
        void DrawTools(const ui::Toolbar& bar) override;
        [[nodiscard]] float ExtraWidth() const override;
        void DrawExtra() override;

        // A panel that was closed starts without it
        void OnOpened() override { m_hasInput = false; }
    private:
        void DrawStats(glm::vec2 position, glm::vec2 size);
    private:
        const ProjectSession& m_session;
        const FrameStats& m_stats;

        bool m_hasInput = false;
        bool m_showStats = true;
        bool m_moreStats = false;
    };
}
