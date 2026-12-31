#include "crimson/scene/entity_copy.hpp"

#include <cassert>
#include <vector>

#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/component_types.hpp"
#include "crimson/reflection/type_registry.hpp"
#include "scene_internal.hpp"

namespace crimson
{
    // The source is only read, which makes no pools in it
    static void CopyComponents(ConstEntity from, Entity to, const TypeRegistry& types, bool inlineInFile)
    {
        for (const TypeInfo& type : Components(types))
        {
            if (type.InlineInFile == inlineInFile)
                to.GetEntities()->CopyComponent(type, *from.GetEntities(), from.GetRaw(), to.GetRaw());
        }
    }

    void CopyInlineComponents(ConstEntity from, Entity to, const TypeRegistry& types)
    {
        CopyComponents(from, to, types, true);
    }

    void CopySceneComponents(ConstEntity from, Entity to, const TypeRegistry& types)
    {
        CopyComponents(from, to, types, false);

        // It isn't an authored component, so it is written the way the engine writes it
        if (const auto* unknown = from.TryGet<UnknownComponents>())
            SceneInternal::Registry(*to.GetEntities()).emplace_or_replace<UnknownComponents>(to.GetRaw(), *unknown);
    }

    static void CopyInstanceOrComponents(ConstEntity from, Entity to, const TypeRegistry& types)
    {
        if (const auto* instance = from.TryGet<SceneInstanceComponent>())
            SceneInternal::Registry(*to.GetEntities()).emplace<SceneInstanceComponent>(to.GetRaw(), *instance);
        else
            CopySceneComponents(from, to, types);
    }

    static void CopyChildren(ConstEntity from, Entity to, const TypeRegistry& types)
    {
        // What is under an instance comes from its scene
        if (from.Has<SceneInstanceComponent>())
            return;

        // The source can be the entities that are copied into, which is a list that grows meanwhile
        const std::vector<entt::entity> children = from.Get<RelationshipComponent>().Children;

        for (const entt::entity handle : children)
        {
            const ConstEntity child = from.GetEntities()->GetEntity(handle);

            if (!child.Has<InstancedComponent>())
                CopyEntity(child, *to.GetEntities(), to, types);
        }
    }

    Entity CopyEntityAlone(ConstEntity from, EntityID id, SceneEntities& to, ConstEntity parent, const TypeRegistry& types)
    {
        const Entity entity = to.Create(id, parent);
        CopyInlineComponents(from, entity, types);
        CopyInstanceOrComponents(from, entity, types);
        return entity;
    }

    void CopyContent(ConstEntity from, Entity to, const TypeRegistry& types)
    {
        CopyInstanceOrComponents(from, to, types);
        CopyChildren(from, to, types);
    }

    Entity CopyEntity(ConstEntity from, SceneEntities& to, ConstEntity parent, const TypeRegistry& types)
    {
        const Entity entity = to.Create(from.Get<IdComponent>().Id, parent);
        CopyInlineComponents(from, entity, types);
        CopyContent(from, entity, types);
        return entity;
    }

    void CopyAsRoot(ConstEntity from, SceneEntities& to, const TypeRegistry& types)
    {
        assert(from.GetEntities() != &to && "What is copied would be gone before it is");

        to.Clear(from.Get<IdComponent>().Id);
        CopyInlineComponents(from, to.GetRoot(), types);
        CopyContent(from, to.GetRoot(), types);
    }

    static void RetargetComponents(std::span<const Entity> entities, const TypeRegistry& types, const EntityRetarget& retarget, bool fromItsScene)
    {
        const auto components = ListComponents(types);

        for (const Entity entity : entities)
        {
            for (const TypeInfo& type : components)
            {
                if (IsFromItsScene(entity, type) != fromItsScene)
                    continue;

                bool refers = false;

                ForEachSingle(entity.Find(type), [&](ConstAnyPtr single)
                {
                    const TypeInfo& value = *single.Type();
                    refers = refers || (value.Kind == ValueKind::Entity && value.EntityId.Get(single));
                });

                if (refers)
                    entity.Patch(type, [&](MutAnyPtr component) { RetargetEntities(component, retarget); });
            }
        }
    }

    void RetargetOwnComponents(std::span<const Entity> entities, const TypeRegistry& types, const EntityRetarget& retarget)
    {
        RetargetComponents(entities, types, retarget, false);
    }

    void RetargetSceneComponents(Entity instance, const TypeRegistry& types, const EntityRetarget& retarget)
    {
        RetargetComponents({ &instance, 1 }, types, retarget, true);
    }
}
