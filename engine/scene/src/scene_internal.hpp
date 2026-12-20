#pragma once
#include <entt/entity/registry.hpp>

#include "crimson/scene/scene_entities.hpp"

namespace crimson
{
    // What the engine works out for a scene itself, like the content of an instance or the world transforms, and so has to
    // write without it being an edit. It is only for that and never for an edit, which goes through SceneEntities' public
    // writes. This header is private to the scene library, so the editor can't include it and make such a write.
    struct SceneInternal
    {
        static entt::registry& Registry(SceneEntities& entities) { return entities.m_registry; }
        static const entt::registry& Registry(const SceneEntities& entities) { return entities.m_registry; }
    };
}
