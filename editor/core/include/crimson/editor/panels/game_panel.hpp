#pragma once
#include <optional>

#include <crimson/core/events.hpp>

#include "crimson/editor/panels/viewport_panel.hpp"
#include "crimson/editor/project_session.hpp"
#include "crimson/editor/view_target.hpp"

namespace crimson::editor
{
    // The game through the scene's main camera, also while it doesn't run. A click into the picture gives the running game
    // the input, and Shift+Esc gives it back.
    class GamePanel final : public ViewportPanel
    {
    public:
        GamePanel(const ViewTarget& target, const ProjectSession& session);

        [[nodiscard]] bool HasInput() const { return m_hasInput && IsOpen(); } // a closed panel isn't drawn, which would drop it

        // True for what the UI mustn't get, as the game has the input
        bool TakeEvent(Event& event);
    protected:
        void Draw() override;
        void OnImageDrawn(glm::vec2 position, glm::vec2 size) override;

        // A panel that was closed starts without it
        void OnOpened() override { m_hasInput = false; }
    private:
        void DrawToolbar();
    private:
        const ViewTarget& m_target;
        const ProjectSession& m_session;

        std::optional<float> m_ratio; // of the picture's sides, or none for the shape of the space there is
        bool m_hasInput = false;
    };
}
