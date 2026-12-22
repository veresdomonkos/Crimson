#pragma once
#include <entt/entity/registry.hpp>

#include "crimson/scene/scene_entities.hpp"

namespace crimson
{
    // The registry, for what the engine works out for a scene itself, like what came from an instance or the world
    // transforms, which SceneEntities has no write for. This header is private to the scene library, so nothing else can
    // make such a write.
    struct SceneInternal
    {
        static entt::registry& Registry(SceneEntities& entities) { return entities.m_registry; }
        static const entt::registry& Registry(const SceneEntities& entities) { return entities.m_registry; }
    };
}
