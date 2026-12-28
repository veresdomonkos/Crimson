#pragma once
#include <glm/glm.hpp>

#include "crimson/scene/entity.hpp"
#include "crimson/scene/scene.hpp"
#include "crimson/types/type_builder.hpp"

namespace crimson::next
{
    // Puts scenes into the one that runs. Every scope has one without adding it.
    class Spawner
    {
    public:
        virtual ~Spawner() = default;

        // At the position in the world, under the scope's own entity. All in it is created when this returns, and runs from the end
        // of the round on. Its top entity, or an invalid one, with an error, if it can't be.
        virtual Entity Spawn(SceneID scene, const glm::vec3& position) = 0;

        // Under another entity, whose scopes it gets everything from
        virtual Entity Spawn(SceneID scene, const glm::vec3& position, Entity parent) = 0;
    };

    inline void Describe(TypeBuilder<Spawner>& spawner) { spawner.Named("Spawner"); }
}
