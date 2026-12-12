#include "crimson/scene/entity_copy.hpp"

#include "crimson/scene/component_registry.hpp"

namespace crimson
{
    // The components the registry knows are copied, those it doesn't and an instance's scene as they are. The source is
    // only read through its const registry, which, unlike asking an entity, makes no pools in it.
    static void CopyComponents(const entt::registry& from, entt::entity source, Entity to, const ComponentRegistry& components)
    {
        for (const ComponentType& type : components.Types())
            type.Copy(from, source, to.GetRegistry(), to.GetHandle());

        if (const auto* instance = from.try_get<SceneInstanceComponent>(source))
            to.GetRegistry().emplace_or_replace<SceneInstanceComponent>(to.GetHandle(), *instance);

        if (const auto* unknown = from.try_get<UnknownComponents>(source))
            to.GetRegistry().emplace_or_replace<UnknownComponents>(to.GetHandle(), *unknown);
    }

    Entity CopyEntity(const SceneEntities& from, entt::entity source, SceneEntities& to, Entity parent, const ComponentRegistry& components, bool withChildren)
    {
        const entt::registry& registry = from.GetRegistry();
        const auto& name = registry.get<NameComponent>(source);

        const Entity entity = to.Create(name.Name, name.Id, parent);
        entity.GetComponent<NameComponent>().Active = name.Active;

        CopyComponents(registry, source, entity, components);

        // What is under an instance comes from its scene
        if (withChildren && !registry.all_of<SceneInstanceComponent>(source))
        {
            // The source can be the entities that are copied into, which is a list that grows meanwhile
            const std::vector<entt::entity> children = registry.get<RelationshipComponent>(source).Children;

            for (const entt::entity child : children)
            {
                if (!registry.all_of<InstancedComponent>(child))
                    CopyEntity(from, child, to, entity, components, true);
            }
        }

        return entity;
    }

    Entity CopyEntity(Entity from, SceneEntities& to, Entity parent, const ComponentRegistry& components, bool withChildren)
    {
        return CopyEntity(*from.GetEntities(), from.GetHandle(), to, parent, components, withChildren);
    }

    void OverwriteEntity(Entity from, Entity to, const ComponentRegistry& components)
    {
        const auto& source = from.GetComponent<NameComponent>();
        auto& target = to.GetComponent<NameComponent>();

        target.Name = source.Name;
        target.Active = source.Active;

        for (const ComponentType& type : components.Types())
        {
            if (!type.InlineInFile && type.Has(to) && !type.Has(from))
                type.Remove(to);
        }

        to.RemoveComponent<SceneInstanceComponent>();
        to.RemoveComponent<UnknownComponents>();

        CopyComponents(from.GetRegistry(), from.GetHandle(), to, components);
    }

    bool SameEntity(Entity a, Entity b, const ComponentRegistry& components)
    {
        const auto& first = a.GetComponent<NameComponent>();
        const auto& second = b.GetComponent<NameComponent>();

        if (first.Name != second.Name || first.Active != second.Active || first.Id != second.Id)
            return false;

        for (const ComponentType& type : components.Types())
        {
            if (type.Has(a) != type.Has(b))
                return false;

            if (type.Has(a) && !type.Equal(a.GetRegistry(), a.GetHandle(), b.GetRegistry(), b.GetHandle()))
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
