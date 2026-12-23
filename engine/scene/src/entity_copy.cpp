#include "crimson/scene/entity_copy.hpp"

#include <functional>
#include <vector>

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

    Entity CopyEntityAlone(ConstEntity from, EntityID id, SceneEntities& to, ConstEntity parent, const TypeRegistry& types)
    {
        // The name and whether it is off are components like the others
        const Entity entity = to.Create(id, parent);
        CopyComponents(from, entity, types);
        return entity;
    }

    Entity CopyEntity(ConstEntity from, SceneEntities& to, ConstEntity parent, const TypeRegistry& types)
    {
        const Entity entity = CopyEntityAlone(from, from.Get<IdComponent>().Id, to, parent, types);

        // What is under an instance comes from its scene
        if (from.Has<SceneInstanceComponent>())
            return entity;

        // The source can be the entities that are copied into, which is a list that grows meanwhile
        const std::vector<entt::entity> children = from.Get<RelationshipComponent>().Children;

        for (const entt::entity handle : children)
        {
            const ConstEntity child = from.GetEntities()->GetEntity(handle);

            if (!child.Has<InstancedComponent>())
                CopyEntity(child, to, entity, types);
        }

        return entity;
    }

    void RetargetEntities(std::span<const Entity> entities, const TypeRegistry& types, const EntityRetarget& retarget)
    {
        // Looked up once for all of the entities
        auto registered = Components(types);
        const std::vector<std::reference_wrapper<const TypeInfo>> components(registered.begin(), registered.end());

        for (const Entity entity : entities)
        {
            for (const TypeInfo& type : components)
            {
                bool refers = false;

                ForEachSingle(entity.Find(type), [&](ConstAnyPtr single)
                {
                    const EntityID* id = single.TryAs<EntityID>();
                    refers = refers || (id && *id);
                });

                if (refers)
                    entity.Patch(type, [&](MutAnyPtr component) { RetargetEntities(component, retarget); });
            }
        }
    }
}
