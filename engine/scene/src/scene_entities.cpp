#include "crimson/scene/scene_entities.hpp"

#include <algorithm>
#include <cassert>
#include <thread>
#include <utility>

#include <glm/glm.hpp>

#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/components.hpp"
#include "crimson/scene/derived_components.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/types/type_info.hpp"

namespace crimson
{
    SceneEntities::SceneEntities()
        : m_changed(&m_registry.storage<entt::reactive>()),
          m_worlds(&m_registry.storage<WorldTransformComponent>()),
          m_inactive(&m_registry.storage<InactiveInHierarchyComponent>())
    {
        // The order of children isn't announced, as no transform follows from it
        m_changed->on_construct<TransformComponent>().on_update<TransformComponent>()
            .on_update<RelationshipComponent>()
            .on_construct<InactiveComponent>().on_destroy<InactiveComponent>();
    }

    Entity SceneEntities::Create(EntityID id, ConstEntity parent)
    {
        const entt::entity handle = m_registry.create();

        m_registry.emplace<IdComponent>(handle, id);
        m_registry.emplace<TransformComponent>(handle);
        m_registry.emplace<RelationshipComponent>(handle);
        m_worlds->emplace(handle);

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

        Detach(entity.GetRaw());
        m_registry.destroy(entity.GetRaw());
    }

    void SceneEntities::Clear()
    {
        m_registry.clear();
        m_roots.clear();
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

        const TransformComponent local = ToLocal(entity, world);
        Patch<TransformComponent>(entity.GetRaw(), [&](TransformComponent& transform) { transform = local; });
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

    ConstEntity SceneEntities::FindEntity(EntityID id) const
    {
        // An unset id would match any entity that has none
        if (!id)
            return {};

        for (const auto [handle, identity] : View<IdComponent>(entt::exclude<InstancedComponent>).each())
        {
            if (identity.Id == id)
                return GetEntity(handle);
        }

        return {};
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

    void SceneEntities::WorkOutChanged() const
    {
        assert(std::this_thread::get_id() == m_thread && "Only the scene's own thread works out world transforms");

        for (const entt::entity handle : *m_changed)
        {
            // What is under a changed entity is worked out with it
            if (!HasChangedAncestor(handle))
                WorkOutFrom(handle);
        }

        m_changed->clear();
    }

    void SceneEntities::WorkOutFrom(entt::entity handle) const
    {
        const RelationshipComponent& relationship = m_registry.get<RelationshipComponent>(handle);
        const entt::entity parent = relationship.Parent;

        const bool inactive = m_registry.all_of<InactiveComponent>(handle) || (parent != entt::null && m_inactive->contains(parent));

        if (!inactive)
            m_inactive->remove(handle);
        else if (!m_inactive->contains(handle))
            m_inactive->emplace(handle);

        // Announced also when only the active state changed, so whoever follows the world transforms hears of both
        const glm::mat4 local = m_registry.get<TransformComponent>(handle).GetLocalMatrix();
        m_worlds->patch(handle, [&](WorldTransformComponent& world) { world.Matrix = parent == entt::null ? local : m_worlds->get(parent).Matrix * local; });

        for (const entt::entity child : relationship.Children)
            WorkOutFrom(child);
    }

    bool SceneEntities::HasChangedAncestor(entt::entity handle) const
    {
        for (entt::entity ancestor = m_registry.get<RelationshipComponent>(handle).Parent; ancestor != entt::null;
            ancestor = m_registry.get<RelationshipComponent>(ancestor).Parent)
        {
            if (m_changed->contains(ancestor))
                return true;
        }

        return false;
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
        SetParentHandle(handle, entt::null);
    }

    void SceneEntities::Attach(entt::entity handle, entt::entity parent)
    {
        SetParentHandle(handle, parent);

        if (parent == entt::null)
            m_roots.push_back(handle);
        else
            m_registry.get<RelationshipComponent>(parent).Children.push_back(handle);
    }

    void SceneEntities::SetParentHandle(entt::entity handle, entt::entity parent)
    {
        m_registry.patch<RelationshipComponent>(handle, [&](RelationshipComponent& relationship) { relationship.Parent = parent; });
    }
}
