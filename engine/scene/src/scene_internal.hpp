#pragma once
#include <entt/entity/registry.hpp>

#include "crimson/scene/scene_entities.hpp"

namespace crimson
{
    // The registry, for what the scene library writes that SceneEntities has no write for, like what came from an instance.
    // This header is private to the library, so nothing else can make such a write.
    struct SceneInternal
    {
        static entt::registry& Registry(SceneEntities& entities) { return entities.m_registry; }
        static const entt::registry& Registry(const SceneEntities& entities) { return entities.m_registry; }
    };
}
