#include "crimson/scene/scene_entities.hpp"

#include <algorithm>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>

#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/scene_observer.hpp"
#include "crimson/types/type_info.hpp"

namespace crimson
{
    Entity SceneEntities::Create(EntityID id, ConstEntity parent)
    {
        const Entity entity = DoCreate(id, parent);

        if (m_observer)
            m_observer->AfterCreate(entity);

        return entity;
    }

    Entity SceneEntities::Create(std::string name, EntityID id, ConstEntity parent)
    {
        // With its name, which is part of what is made
        const Entity entity = DoCreate(std::move(name), id, parent);

        if (m_observer)
            m_observer->AfterCreate(entity);

        return entity;
    }

    void SceneEntities::Destroy(ConstEntity entity)
    {
        if (m_observer && entity)
            m_observer->BeforeDestroy(GetEntity(entity.GetRaw()));

        DoDestroy(entity);
    }

    void SceneEntities::Clear()
    {
        if (m_observer)
        {
            for (const entt::entity root : m_roots)
                m_observer->BeforeDestroy({ root, this });
        }

        DoClear();
    }

    bool SceneEntities::SetParent(ConstEntity entity, ConstEntity parent)
    {
        const Reparent check = CheckParent(entity, parent);

        if (check == Reparent::Moves)
        {
            NotifyPlaceWrite(entity.GetRaw());

            // It is kept where it is in the world, which writes its local transform
            NotifyComponentWrite(entity.GetRaw(), TypeOf<TransformComponent>());
        }

        return ApplyReparent(entity, parent, check);
    }

    bool SceneEntities::Move(ConstEntity entity, ConstEntity parent, size_t index)
    {
        const Reparent check = CheckParent(entity, parent);

        switch (check)
        {
        case Reparent::Refused:
            return false;

        case Reparent::Moves:
            NotifyPlaceWrite(entity.GetRaw());
            NotifyComponentWrite(entity.GetRaw(), TypeOf<TransformComponent>());
            break;

        case Reparent::Unchanged:
            if (MovesWithin(entity, index))
                NotifyPlaceWrite(entity.GetRaw());
            break;
        }

        ApplyReparent(entity, parent, check);
        DoSetSiblingIndex(entity, index);
        return true;
    }

    void SceneEntities::SetSiblingIndex(ConstEntity entity, size_t index)
    {
        if (MovesWithin(entity, index))
            NotifyPlaceWrite(entity.GetRaw());

        DoSetSiblingIndex(entity, index);
    }

    void SceneEntities::NotifyComponentWrite(entt::entity handle, const TypeInfo& component)
    {
        if (m_observer)
            m_observer->BeforeComponentWrite({ handle, this }, component);
    }

    void SceneEntities::NotifyPlaceWrite(entt::entity handle)
    {
        if (m_observer)
            m_observer->BeforePlaceWrite({ handle, this });
    }

    SceneEntities::Reparent SceneEntities::CheckParent(ConstEntity entity, ConstEntity parent) const
    {
        // A stale handle must not reach the registry, where it would act on whatever entity now holds its slot
        if (!entity || (parent.GetRaw() != entt::null && !parent))
            return Reparent::Refused;

        const entt::entity newParent = parent ? parent.GetRaw() : entt::null;

        for (entt::entity ancestor = newParent; ancestor != entt::null; ancestor = m_registry.get<RelationshipComponent>(ancestor).Parent)
        {
            if (ancestor == entity.GetRaw())
                return Reparent::Refused;
        }

        return m_registry.get<RelationshipComponent>(entity.GetRaw()).Parent == newParent ? Reparent::Unchanged : Reparent::Moves;
    }

    bool SceneEntities::MovesWithin(ConstEntity entity, size_t index) const
    {
        const std::vector<entt::entity>& siblings = SiblingsOf(entity.GetRaw());
        const size_t now = static_cast<size_t>(std::ranges::find(siblings, entity.GetRaw()) - siblings.begin());

        // Taken out and put back, so the last place is the one before the end
        return std::min(index, siblings.size() - 1) != now;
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
        NotifyComponentWrite(handle, component);
        DoPatch(handle, component, change);
    }

    void SceneEntities::Emplace(entt::entity handle, const TypeInfo& component)
    {
        NotifyComponentWrite(handle, component);
        DoEmplace(handle, component);
    }

    void SceneEntities::Remove(entt::entity handle, const TypeInfo& component)
    {
        // Nothing is written when it isn't there
        if (Has(handle, component))
            NotifyComponentWrite(handle, component);

        DoRemove(handle, component);
    }

    void SceneEntities::CopyComponent(const TypeInfo& component, const SceneEntities& from, entt::entity source, entt::entity target)
    {
        // Nothing is written when the source has none
        if (from.Has(source, component))
            NotifyComponentWrite(target, component);

        DoCopyComponent(component, from, source, target);
    }

    void SceneEntities::DoPatch(entt::entity handle, const TypeInfo& component, const std::function<void(MutAnyPtr)>& change)
    {
        const ComponentInfo& info = *ComponentOf(component);
        assert(info.Has(m_registry, handle));
        info.Patch(m_registry, handle, change);
    }

    void SceneEntities::DoEmplace(entt::entity handle, const TypeInfo& component)
    {
        const ComponentInfo& info = *ComponentOf(component);
        assert(!info.Has(m_registry, handle));
        info.Add(m_registry, handle);
    }

    void SceneEntities::DoRemove(entt::entity handle, const TypeInfo& component)
    {
        ComponentOf(component)->Remove(m_registry, handle);
    }

    void SceneEntities::DoCopyComponent(const TypeInfo& component, const SceneEntities& from, entt::entity source, entt::entity target)
    {
        ComponentOf(component)->Copy(from.m_registry, source, m_registry, target);
    }

    Entity SceneEntities::DoCreate(EntityID id, ConstEntity parent)
    {
        const entt::entity handle = m_registry.create();

        m_registry.emplace<IdComponent>(handle, id);
        m_registry.emplace<TransformComponent>(handle);
        m_registry.emplace<RelationshipComponent>(handle);

        Attach(handle, parent ? parent.GetRaw() : entt::null);
        return { handle, this };
    }

    Entity SceneEntities::DoCreate(std::string name, EntityID id, ConstEntity parent)
    {
        const Entity entity = DoCreate(id, parent);
        m_registry.emplace<NameComponent>(entity.GetRaw(), std::move(name));
        return entity;
    }

    void SceneEntities::DoDestroy(ConstEntity entity)
    {
        if (!entity)
            return;

        // Each child removes itself from this list, so it needs a copy
        const std::vector<entt::entity> children = Get<RelationshipComponent>(entity.GetRaw()).Children;
        for (const entt::entity child : children)
            DoDestroy({ child, this });

        Detach(entity.GetRaw());
        m_registry.destroy(entity.GetRaw());
    }

    void SceneEntities::DoClear()
    {
        m_registry.clear();
        m_roots.clear();
    }

    bool SceneEntities::ApplyReparent(ConstEntity entity, ConstEntity parent, Reparent check)
    {
        if (check != Reparent::Moves)
            return check == Reparent::Unchanged;

        const entt::entity newParent = parent ? parent.GetRaw() : entt::null;

        const glm::mat4 world = ComputeWorldMatrix(entity);
        const glm::mat4 parentWorld = ComputeWorldMatrix(parent);

        Detach(entity.GetRaw());
        Attach(entity.GetRaw(), newParent);

        m_registry.get<TransformComponent>(entity.GetRaw()).SetFromMatrix(glm::inverse(parentWorld) * world);
        return true;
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

    glm::mat4 SceneEntities::ComputeWorldMatrix(ConstEntity entity) const
    {
        if (!entity)
            return glm::mat4(1.0f);

        const entt::entity parent = Get<RelationshipComponent>(entity.GetRaw()).Parent;
        const glm::mat4 local = Get<TransformComponent>(entity.GetRaw()).GetLocalMatrix();

        return parent == entt::null ? local : ComputeWorldMatrix({ parent, this }) * local;
    }

    void SceneEntities::DoSetSiblingIndex(ConstEntity entity, size_t index)
    {
        std::vector<entt::entity>& siblings = SiblingsOf(entity.GetRaw());

        std::erase(siblings, entity.GetRaw());
        siblings.insert(siblings.begin() + static_cast<std::ptrdiff_t>(std::min(index, siblings.size())), entity.GetRaw());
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
        m_registry.get<RelationshipComponent>(handle).Parent = entt::null;
    }

    void SceneEntities::Attach(entt::entity handle, entt::entity parent)
    {
        m_registry.get<RelationshipComponent>(handle).Parent = parent;

        if (parent == entt::null)
            m_roots.push_back(handle);
        else
            m_registry.get<RelationshipComponent>(parent).Children.push_back(handle);
    }
}
