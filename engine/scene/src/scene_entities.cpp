#include "crimson/scene/scene_entities.hpp"

#include <algorithm>
#include <cassert>
#include <utility>

#include <glm/glm.hpp>

#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/components.hpp"
#include "crimson/scene/derived_components.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/types/type_info.hpp"

namespace crimson
{
    Entity SceneEntities::Create(EntityID id, ConstEntity parent)
    {
        const entt::entity handle = m_registry.create();

        m_registry.emplace<IdComponent>(handle, id);
        if (id)
            m_byId.try_emplace(id, handle);

        m_registry.emplace<TransformComponent>(handle);
        m_registry.emplace<RelationshipComponent>(handle);
        m_registry.emplace<WorldTransformComponent>(handle);

        Attach(handle, parent ? parent.GetRaw() : entt::null);
        return { handle, this };
    }

    Entity SceneEntities::Create(std::string name, EntityID id, ConstEntity parent)
    {
        const Entity entity = Create(id, parent);
        m_registry.emplace<NameComponent>(entity.GetRaw(), std::move(name));
        return entity;
    }

    void SceneEntities::Destroy(ConstEntity entity)
    {
        if (!entity)
            return;

        // Each child removes itself from this list, so it needs a copy
        const std::vector<entt::entity> children = Get<RelationshipComponent>(entity.GetRaw()).Children;
        for (const entt::entity child : children)
            Destroy({ child, this });

        if (const auto found = m_byId.find(Get<IdComponent>(entity.GetRaw()).Id); found != m_byId.end() && found->second == entity.GetRaw())
            m_byId.erase(found);

        Detach(entity.GetRaw());
        m_registry.destroy(entity.GetRaw());
    }

    void SceneEntities::Clear()
    {
        m_registry.clear();
        m_roots.clear();
        m_byId.clear();
    }

    bool SceneEntities::CanBeUnder(ConstEntity entity, ConstEntity parent) const
    {
        // A stale handle must not reach the registry, where it would act on whatever entity now holds its slot
        if (!entity || (parent.GetRaw() != entt::null && !parent))
            return false;

        for (entt::entity ancestor = parent.GetRaw(); ancestor != entt::null; ancestor = m_registry.get<RelationshipComponent>(ancestor).Parent)
        {
            if (ancestor == entity.GetRaw())
                return false;
        }

        return true;
    }

    bool SceneEntities::SetParent(ConstEntity entity, ConstEntity parent)
    {
        if (!CanBeUnder(entity, parent))
            return false;

        if (entity.Get<RelationshipComponent>().Parent == parent.GetRaw())
            return true;

        const glm::mat4 world = entity.Get<WorldTransformComponent>().Matrix;

        Detach(entity.GetRaw());
        Attach(entity.GetRaw(), parent.GetRaw());

        m_registry.replace<TransformComponent>(entity.GetRaw(), ToLocal(entity, world));
        return true;
    }

    bool SceneEntities::Move(ConstEntity entity, ConstEntity parent, size_t index)
    {
        if (!SetParent(entity, parent))
            return false;

        SetSiblingIndex(entity, index);
        return true;
    }

    void SceneEntities::SetSiblingIndex(ConstEntity entity, size_t index)
    {
        std::vector<entt::entity>& siblings = SiblingsOf(entity.GetRaw());

        std::erase(siblings, entity.GetRaw());
        siblings.insert(siblings.begin() + static_cast<std::ptrdiff_t>(std::min(index, siblings.size())), entity.GetRaw());
    }

    bool SceneEntities::Has(entt::entity handle, const TypeInfo& component) const
    {
        return ComponentOf(component)->Has(m_registry, handle);
    }

    ConstAnyPtr SceneEntities::Find(entt::entity handle, const TypeInfo& component) const
    {
        return ComponentOf(component)->Find(m_registry, handle);
    }

    void SceneEntities::Patch(entt::entity handle, const TypeInfo& component, const std::function<void(MutAnyPtr)>& change)
    {
        const ComponentInfo& info = *ComponentOf(component);
        assert(info.Has(m_registry, handle));
        info.Patch(m_registry, handle, change);
    }

    void SceneEntities::Emplace(entt::entity handle, const TypeInfo& component)
    {
        const ComponentInfo& info = *ComponentOf(component);
        assert(!info.Has(m_registry, handle));
        info.Add(m_registry, handle);
    }

    void SceneEntities::Remove(entt::entity handle, const TypeInfo& component)
    {
        ComponentOf(component)->Remove(m_registry, handle);
    }

    void SceneEntities::CopyComponent(const TypeInfo& component, const SceneEntities& from, entt::entity source, entt::entity target)
    {
        ComponentOf(component)->Copy(from.m_registry, source, m_registry, target);
    }

    std::unordered_map<EntityID, EntityID> SceneEntities::RenewIds()
    {
        assert(View<InstancedComponent>().empty() && "The ids of what is in an instance follow from its own");

        std::unordered_map<EntityID, EntityID> renewed;
        m_byId.clear();

        for (const auto [handle, identity] : m_registry.view<IdComponent>().each())
        {
            const EntityID id = EntityID::Generate();
            renewed.emplace(identity.Id, id);
            m_byId.emplace(id, handle);
            identity.Id = id;
        }

        return renewed;
    }

    ConstEntity SceneEntities::FindEntity(EntityID id) const
    {
        const auto found = m_byId.find(id);
        return found != m_byId.end() ? GetEntity(found->second) : ConstEntity{};
    }

    Entity SceneEntities::FindEntity(EntityID id)
    {
        const ConstEntity found = std::as_const(*this).FindEntity(id);
        return found ? GetEntity(found.GetRaw()) : Entity{};
    }

    Entity SceneEntities::GetEntity(entt::entity handle)
    {
        return { handle, this };
    }

    ConstEntity SceneEntities::GetEntity(entt::entity handle) const
    {
        return { handle, this };
    }

    TransformComponent SceneEntities::ToLocal(ConstEntity entity, const glm::mat4& world) const
    {
        const entt::entity parent = Get<RelationshipComponent>(entity.GetRaw()).Parent;

        TransformComponent transform = Get<TransformComponent>(entity.GetRaw());
        transform.SetFromMatrix(parent == entt::null ? world : glm::inverse(Get<WorldTransformComponent>(parent).Matrix) * world);
        return transform;
    }

    size_t SceneEntities::GetSiblingIndex(ConstEntity entity) const
    {
        const std::vector<entt::entity>& siblings = SiblingsOf(entity.GetRaw());
        return static_cast<size_t>(std::ranges::find(siblings, entity.GetRaw()) - siblings.begin());
    }

    const std::vector<entt::entity>& SceneEntities::SiblingsOf(entt::entity handle) const
    {
        const entt::entity parent = m_registry.get<RelationshipComponent>(handle).Parent;
        return parent == entt::null ? m_roots : m_registry.get<RelationshipComponent>(parent).Children;
    }

    std::vector<entt::entity>& SceneEntities::SiblingsOf(entt::entity handle)
    {
        const entt::entity parent = m_registry.get<RelationshipComponent>(handle).Parent;
        return parent == entt::null ? m_roots : m_registry.get<RelationshipComponent>(parent).Children;
    }

    void SceneEntities::Detach(entt::entity handle)
    {
        std::erase(SiblingsOf(handle), handle);
        m_registry.patch<RelationshipComponent>(handle, [](RelationshipComponent& relationship) { relationship.Parent = entt::null; });
    }

    void SceneEntities::Attach(entt::entity handle, entt::entity parent)
    {
        m_registry.patch<RelationshipComponent>(handle, [&](RelationshipComponent& relationship) { relationship.Parent = parent; });

        if (parent == entt::null)
            m_roots.push_back(handle);
        else
            m_registry.get<RelationshipComponent>(parent).Children.push_back(handle);
    }
}
