#include "crimson/scene/entity_copy.hpp"

#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/component_types.hpp"
#include "crimson/types/type_registry.hpp"
#include "scene_internal.hpp"

namespace crimson
{
    // The components the registry knows are copied, those it doesn't and an instance's scene as they are. The source is only
    // read, which makes no pools in it.
    static void CopyComponents(ConstEntity from, Entity to, const TypeRegistry& types)
    {
        for (const TypeInfo& type : Components(types))
            to.GetEntities()->CopyComponent(type, *from.GetEntities(), from.GetRaw(), to.GetRaw());

        // What the scene keeps for itself isn't an authored component, so it is written the way the engine writes it
        entt::registry& registry = SceneInternal::Registry(*to.GetEntities());

        if (const auto* instance = from.TryGet<SceneInstanceComponent>())
            registry.emplace_or_replace<SceneInstanceComponent>(to.GetRaw(), *instance);

        if (const auto* unknown = from.TryGet<UnknownComponents>())
            registry.emplace_or_replace<UnknownComponents>(to.GetRaw(), *unknown);
    }

    Entity CopyEntity(ConstEntity from, SceneEntities& to, ConstEntity parent, const TypeRegistry& types, bool withChildren)
    {
        // The name and whether it is off are components like the others
        const Entity entity = to.Create(from.Get<IdComponent>().Id, parent);

        CopyComponents(from, entity, types);

        // What is under an instance comes from its scene
        if (withChildren && !from.Has<SceneInstanceComponent>())
        {
            // The source can be the entities that are copied into, which is a list that grows meanwhile
            const std::vector<entt::entity> children = from.Get<RelationshipComponent>().Children;

            for (const entt::entity handle : children)
            {
                const ConstEntity child = from.GetEntities()->GetEntity(handle);

                if (!child.Has<InstancedComponent>())
                    CopyEntity(child, to, entity, types, true);
            }
        }

        return entity;
    }

    std::unordered_map<EntityID, EntityID> RenewEntityIds(SceneEntities& entities)
    {
        std::unordered_map<EntityID, EntityID> renamed;

        // Written by the engine: an id is identity, which only a creation and this give
        for (const auto [handle, identity] : SceneInternal::Registry(entities).view<IdComponent>(entt::exclude<InstancedComponent>).each())
        {
            const EntityID id = EntityID::Generate();
            renamed.emplace(identity.Id, id);
            identity.Id = id;
        }

        return renamed;
    }
}
