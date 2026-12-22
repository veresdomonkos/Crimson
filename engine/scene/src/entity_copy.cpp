#include "crimson/scene/entity_copy.hpp"

#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/component_types.hpp"
#include "crimson/types/type_registry.hpp"
#include "scene_internal.hpp"

namespace crimson
{
    // The components the registry knows are copied, those it doesn't and an instance's scene as they are. The source is only
    // read, which, unlike asking an entity, makes no pools in it.
    static void CopyComponents(const SceneEntities& from, entt::entity source, Entity to, const TypeRegistry& types)
    {
        for (const TypeInfo& type : Components(types))
            to.GetEntities()->CopyComponent(type, from, source, to.GetRaw());

        // What the scene keeps for itself isn't an authored component, so it is written the way the engine writes it
        entt::registry& registry = SceneInternal::Registry(*to.GetEntities());

        if (const auto* instance = from.TryGet<SceneInstanceComponent>(source))
            registry.emplace_or_replace<SceneInstanceComponent>(to.GetRaw(), *instance);

        if (const auto* unknown = from.TryGet<UnknownComponents>(source))
            registry.emplace_or_replace<UnknownComponents>(to.GetRaw(), *unknown);
    }

    Entity CopyEntity(const SceneEntities& from, entt::entity source, SceneEntities& to, ConstEntity parent, const TypeRegistry& types, bool withChildren)
    {
        // The name and whether it is off are components like the others
        const Entity entity = to.Create(from.Get<IdComponent>(source).Id, parent);

        CopyComponents(from, source, entity, types);

        // What is under an instance comes from its scene
        if (withChildren && !from.Has<SceneInstanceComponent>(source))
        {
            // The source can be the entities that are copied into, which is a list that grows meanwhile
            const std::vector<entt::entity> children = from.Get<RelationshipComponent>(source).Children;

            for (const entt::entity child : children)
            {
                if (!from.Has<InstancedComponent>(child))
                    CopyEntity(from, child, to, entity, types, true);
            }
        }

        return entity;
    }

    Entity CopyEntity(ConstEntity from, SceneEntities& to, ConstEntity parent, const TypeRegistry& types, bool withChildren)
    {
        return CopyEntity(*from.GetEntities(), from.GetRaw(), to, parent, types, withChildren);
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
