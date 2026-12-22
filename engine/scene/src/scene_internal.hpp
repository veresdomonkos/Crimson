#pragma once
#include <entt/entity/registry.hpp>

#include "crimson/scene/entity.hpp"
#include "crimson/scene/scene_entities.hpp"
#include "crimson/scene/scene_observer.hpp"

namespace crimson
{
    class TypeRegistry;

    // What the engine works out for a scene itself, like the content of an instance or the world transforms, and so has to
    // write without it being an edit. It is only for that and never for an edit, which goes through SceneEntities' public
    // writes. This header is private to the scene library, so the editor can't include it and make such a write.
    struct SceneInternal
    {
        static entt::registry& Registry(SceneEntities& entities) { return entities.m_registry; }
        static const entt::registry& Registry(const SceneEntities& entities) { return entities.m_registry; }

        // Who is told of the public writes, and null for nobody
        static SceneObserver* Observer(const SceneEntities& entities) { return entities.m_observer; }

        // The writes of SceneEntities that don't tell the observer, for what the engine derives, like what an instance made
        static Entity Create(SceneEntities& entities, EntityID id, ConstEntity parent) { return entities.DoCreate(id, parent); }
        static void Destroy(SceneEntities& entities, ConstEntity entity) { entities.DoDestroy(entity); }
        static void Clear(SceneEntities& entities) { entities.DoClear(); }

        static void CopyComponent(SceneEntities& entities, const TypeInfo& component, const SceneEntities& from, entt::entity source, entt::entity target)
        {
            entities.DoCopyComponent(component, from, source, target);
        }

        // CopyEntity for what the engine derives, which makes the copies and writes their components without telling the observer
        static Entity CopyEntityDerived(const SceneEntities& from, entt::entity source, SceneEntities& to, ConstEntity parent, const TypeRegistry& types, bool withChildren);
    };
}
