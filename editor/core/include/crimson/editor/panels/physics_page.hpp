#pragma once
#include <crimson/scene/project/physics_settings.hpp>

namespace crimson::editor
{
    // The page of the Project Settings that edits gravity and the collision layers
    namespace physics_page
    {
        // Returns whether it changed the settings
        bool Draw(PhysicsSettings& settings);

        // Whether no name of a layer has a problem
        [[nodiscard]] bool NamesAreFine(const PhysicsSettings& settings);
    }
}
