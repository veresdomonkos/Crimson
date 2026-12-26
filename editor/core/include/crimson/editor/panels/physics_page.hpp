#pragma once
#include <optional>

#include <crimson/scene/project/physics_settings.hpp>

#include "crimson/editor/ui/pages.hpp"

namespace crimson::editor
{
    namespace physics_page
    {
        // Whether no name of a layer has a problem
        [[nodiscard]] bool NamesAreFine(const PhysicsSettings& settings);
    }

    // The page of the Project Settings that edits gravity and the collision layers
    class PhysicsPage
    {
    public:
        // Returns whether it changed the settings
        bool Draw(PhysicsSettings& settings);
    private:
        bool DrawGravity(glm::vec3& gravity);
        void DrawDrop(float gravity);
        static bool DrawLayers(PhysicsSettings& settings);
        bool DrawPairs(PhysicsSettings& settings);
    private:
        // The falling ball starts over when gravity changes, and when the page is shown again
        float m_dropGravity = 0.0f;
        double m_dropStart = 0.0;
        double m_lastDrawn = -1.0;

        std::optional<ui::page::Cell> m_pointed; // of the table, as of the last frame
    };
}
