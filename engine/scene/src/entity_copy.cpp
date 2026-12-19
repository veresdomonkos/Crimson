#include "crimson/scene/entity_copy.hpp"

#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/component_types.hpp"
#include "crimson/types/type_registry.hpp"

namespace crimson
{
    // The components the registry knows are copied, those it doesn't and an instance's scene as they are. The source is
    // only read through its const registry, which, unlike asking an entity, makes no pools in it.
    static void CopyComponents(const entt::registry& from, entt::entity source, Entity to, const TypeRegistry& types)
    {
        for (const TypeInfo& type : Components(types))
            ComponentOf(type)->Copy(from, source, to.GetRegistry(), to.GetRaw());

        if (const auto* instance = from.try_get<SceneInstanceComponent>(source))
            to.GetRegistry().emplace_or_replace<SceneInstanceComponent>(to.GetRaw(), *instance);

        if (const auto* unknown = from.try_get<UnknownComponents>(source))
            to.GetRegistry().emplace_or_replace<UnknownComponents>(to.GetRaw(), *unknown);
    }

    Entity CopyEntity(const SceneEntities& from, entt::entity source, SceneEntities& to, Entity parent, const TypeRegistry& types, bool withChildren)
    {
        const entt::registry& registry = from.GetRegistry();
        const auto& name = registry.get<NameComponent>(source);

        const Entity entity = to.Create(name.Name, name.Id, parent);
        entity.GetComponent<NameComponent>().Active = name.Active;

        CopyComponents(registry, source, entity, types);

        // What is under an instance comes from its scene
        if (withChildren && !registry.all_of<SceneInstanceComponent>(source))
        {
            // The source can be the entities that are copied into, which is a list that grows meanwhile
            const std::vector<entt::entity> children = registry.get<RelationshipComponent>(source).Children;

            for (const entt::entity child : children)
            {
                if (!registry.all_of<InstancedComponent>(child))
                    CopyEntity(from, child, to, entity, types, true);
            }
        }

        return entity;
    }

    Entity CopyEntity(Entity from, SceneEntities& to, Entity parent, const TypeRegistry& types, bool withChildren)
    {
        return CopyEntity(*from.GetEntities(), from.GetRaw(), to, parent, types, withChildren);
    }

    std::unordered_map<EntityID, EntityID> RenewEntityIds(SceneEntities& entities)
    {
        std::unordered_map<EntityID, EntityID> renamed;

        for (const auto [handle, name] : entities.GetRegistry().view<NameComponent>(entt::exclude<InstancedComponent>).each())
        {
            const EntityID id = EntityID::Generate();
            renamed.emplace(name.Id, id);
            name.Id = id;
        }

        return renamed;
    }

    void OverwriteEntity(Entity from, Entity to, const TypeRegistry& types)
    {
        const auto& source = from.GetComponent<NameComponent>();
        auto& target = to.GetComponent<NameComponent>();

        target.Name = source.Name;
        target.Active = source.Active;

        for (const TypeInfo& type : Components(types))
        {
            const ComponentFacet& component = *ComponentOf(type);

            if (!type.InlineInFile && component.Has(to) && !component.Has(from))
                component.Remove(to);
        }

        to.RemoveComponent<SceneInstanceComponent>();
        to.RemoveComponent<UnknownComponents>();

        CopyComponents(from.GetRegistry(), from.GetRaw(), to, types);
    }

    bool SameEntity(Entity a, Entity b, const TypeRegistry& types)
    {
        const auto& first = a.GetComponent<NameComponent>();
        const auto& second = b.GetComponent<NameComponent>();

        if (first.Name != second.Name || first.Active != second.Active || first.Id != second.Id)
            return false;

        for (const TypeInfo& type : Components(types))
        {
            const ComponentFacet& component = *ComponentOf(type);

            if (component.Has(a) != component.Has(b))
                return false;

            if (component.Has(a) && !component.Equal(a.GetRegistry(), a.GetRaw(), b.GetRegistry(), b.GetRaw()))
                return false;
        }

        const auto* firstInstance = a.TryGetComponent<SceneInstanceComponent>();
        const auto* secondInstance = b.TryGetComponent<SceneInstanceComponent>();

        if (static_cast<bool>(firstInstance) != static_cast<bool>(secondInstance) || (firstInstance && firstInstance->Scene != secondInstance->Scene))
            return false;

        const auto* firstUnknown = a.TryGetComponent<UnknownComponents>();
        const auto* secondUnknown = b.TryGetComponent<UnknownComponents>();

        if (static_cast<bool>(firstUnknown) != static_cast<bool>(secondUnknown))
            return false;

        return !firstUnknown || firstUnknown->Components == secondUnknown->Components;
    }
}
