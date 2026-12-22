#include "crimson/scene/entity_copy.hpp"

#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/component_types.hpp"
#include "crimson/types/type_registry.hpp"
#include "scene_internal.hpp"

namespace crimson
{
    namespace
    {
        // How the copies are written, which is through the public API for an edit and through SceneInternal for what the
        // engine derives, so the observer of the entities that are copied into is told only of the first
        struct AuthoredWrites
        {
            static Entity Create(SceneEntities& to, EntityID id, ConstEntity parent) { return to.Create(id, parent); }

            static void CopyComponent(SceneEntities& to, const TypeInfo& type, const SceneEntities& from, entt::entity source, entt::entity target)
            {
                to.CopyComponent(type, from, source, target);
            }
        };

        struct DerivedWrites
        {
            static Entity Create(SceneEntities& to, EntityID id, ConstEntity parent) { return SceneInternal::Create(to, id, parent); }

            static void CopyComponent(SceneEntities& to, const TypeInfo& type, const SceneEntities& from, entt::entity source, entt::entity target)
            {
                SceneInternal::CopyComponent(to, type, from, source, target);
            }
        };

        // The components the registry knows are copied, those it doesn't and an instance's scene as they are. The source is
        // only read, which, unlike asking an entity, makes no pools in it.
        template <typename Writes>
        void CopyComponents(const SceneEntities& from, entt::entity source, Entity to, const TypeRegistry& types)
        {
            for (const TypeInfo& type : Components(types))
                Writes::CopyComponent(*to.GetEntities(), type, from, source, to.GetRaw());

            // What the scene keeps for itself isn't an authored component, so it is written the way the engine writes it
            entt::registry& registry = SceneInternal::Registry(*to.GetEntities());

            if (const auto* instance = from.TryGet<SceneInstanceComponent>(source))
                registry.emplace_or_replace<SceneInstanceComponent>(to.GetRaw(), *instance);

            if (const auto* unknown = from.TryGet<UnknownComponents>(source))
                registry.emplace_or_replace<UnknownComponents>(to.GetRaw(), *unknown);
        }

        template <typename Writes>
        Entity CopyEntityWith(const SceneEntities& from, entt::entity source, SceneEntities& to, ConstEntity parent, const TypeRegistry& types, bool withChildren)
        {
            // The name and whether it is off are components like the others
            const Entity entity = Writes::Create(to, from.Get<IdComponent>(source).Id, parent);

            CopyComponents<Writes>(from, source, entity, types);

            // What is under an instance comes from its scene
            if (withChildren && !from.Has<SceneInstanceComponent>(source))
            {
                // The source can be the entities that are copied into, which is a list that grows meanwhile
                const std::vector<entt::entity> children = from.Get<RelationshipComponent>(source).Children;

                for (const entt::entity child : children)
                {
                    if (!from.Has<InstancedComponent>(child))
                        CopyEntityWith<Writes>(from, child, to, entity, types, true);
                }
            }

            return entity;
        }
    }

    Entity CopyEntity(const SceneEntities& from, entt::entity source, SceneEntities& to, ConstEntity parent, const TypeRegistry& types, bool withChildren)
    {
        return CopyEntityWith<AuthoredWrites>(from, source, to, parent, types, withChildren);
    }

    Entity SceneInternal::CopyEntityDerived(const SceneEntities& from, entt::entity source, SceneEntities& to, ConstEntity parent, const TypeRegistry& types, bool withChildren)
    {
        return CopyEntityWith<DerivedWrites>(from, source, to, parent, types, withChildren);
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

    bool SameEntity(ConstEntity a, ConstEntity b, const TypeRegistry& types)
    {
        if (a.Get<IdComponent>().Id != b.Get<IdComponent>().Id)
            return false;

        for (const TypeInfo& type : Components(types))
        {
            const ConstAnyPtr inA = a.Find(type);
            const ConstAnyPtr inB = b.Find(type);

            // Neither having it is the same too, though two empty pointers aren't equal
            if ((inA || inB) && !Equal(inA, inB))
                return false;
        }

        const auto* firstInstance = a.TryGet<SceneInstanceComponent>();
        const auto* secondInstance = b.TryGet<SceneInstanceComponent>();

        if (static_cast<bool>(firstInstance) != static_cast<bool>(secondInstance) || (firstInstance && firstInstance->Scene != secondInstance->Scene))
            return false;

        const auto* firstUnknown = a.TryGet<UnknownComponents>();
        const auto* secondUnknown = b.TryGet<UnknownComponents>();

        if (static_cast<bool>(firstUnknown) != static_cast<bool>(secondUnknown))
            return false;

        return !firstUnknown || firstUnknown->Components == secondUnknown->Components;
    }
}
