#include "crimson/scene/scene_entities.hpp"

#include <algorithm>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>

#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/types/type_info.hpp"

namespace crimson
{
    Entity SceneEntities::Create(EntityID id, Entity parent)
    {
        return DoCreate(id, parent);
    }

    Entity SceneEntities::Create(std::string name, EntityID id, Entity parent)
    {
        return DoCreate(std::move(name), id, parent);
    }

    void SceneEntities::Destroy(Entity entity)
    {
        DoDestroy(entity);
    }

    void SceneEntities::Clear()
    {
        DoClear();
    }

    bool SceneEntities::SetParent(Entity entity, Entity parent)
    {
        return DoSetParent(entity, parent);
    }

    bool SceneEntities::Move(Entity entity, Entity parent, size_t index)
    {
        return DoMove(entity, parent, index);
    }

    void SceneEntities::SetSiblingIndex(Entity entity, size_t index)
    {
        DoSetSiblingIndex(entity, index);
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
        DoPatch(handle, component, change);
    }

    void SceneEntities::Emplace(entt::entity handle, const TypeInfo& component)
    {
        DoEmplace(handle, component);
    }

    void SceneEntities::Remove(entt::entity handle, const TypeInfo& component)
    {
        DoRemove(handle, component);
    }

    void SceneEntities::CopyComponent(const TypeInfo& component, const SceneEntities& from, entt::entity source, entt::entity target)
    {
        DoCopyComponent(component, from, source, target);
    }

    void SceneEntities::DoPatch(entt::entity handle, const TypeInfo& component, const std::function<void(MutAnyPtr)>& change)
    {
        const ComponentFacet& facet = *ComponentOf(component);
        assert(facet.Has(m_registry, handle));
        facet.Patch(m_registry, handle, change);
    }

    void SceneEntities::DoEmplace(entt::entity handle, const TypeInfo& component)
    {
        const ComponentFacet& facet = *ComponentOf(component);
        assert(!facet.Has(m_registry, handle));
        facet.Add(m_registry, handle);
    }

    void SceneEntities::DoRemove(entt::entity handle, const TypeInfo& component)
    {
        ComponentOf(component)->Remove(m_registry, handle);
    }

    void SceneEntities::DoCopyComponent(const TypeInfo& component, const SceneEntities& from, entt::entity source, entt::entity target)
    {
        ComponentOf(component)->Copy(from.m_registry, source, m_registry, target);
    }

    Entity SceneEntities::DoCreate(EntityID id, Entity parent)
    {
        const entt::entity handle = m_registry.create();

        m_registry.emplace<IdComponent>(handle, id);
        m_registry.emplace<TransformComponent>(handle);
        m_registry.emplace<RelationshipComponent>(handle);

        Attach(handle, parent ? parent.GetRaw() : entt::null);
        return { handle, this };
    }

    Entity SceneEntities::DoCreate(std::string name, EntityID id, Entity parent)
    {
        const Entity entity = DoCreate(id, parent);
        m_registry.emplace<NameComponent>(entity.GetRaw(), std::move(name));
        return entity;
    }

    void SceneEntities::DoDestroy(Entity entity)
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

    bool SceneEntities::DoSetParent(Entity entity, Entity parent)
    {
        // A stale handle must not reach the registry, where it would act on whatever entity now holds its slot
        if (!entity || (parent.GetRaw() != entt::null && !parent))
            return false;

        const entt::entity newParent = parent ? parent.GetRaw() : entt::null;

        for (entt::entity ancestor = newParent; ancestor != entt::null; ancestor = m_registry.get<RelationshipComponent>(ancestor).Parent)
        {
            if (ancestor == entity.GetRaw())
                return false;
        }

        if (Get<RelationshipComponent>(entity.GetRaw()).Parent == newParent)
            return true;

        const glm::mat4 world = ComputeWorldMatrix(entity);
        const glm::mat4 parentWorld = ComputeWorldMatrix(parent);

        Detach(entity.GetRaw());
        Attach(entity.GetRaw(), newParent);

        m_registry.get<TransformComponent>(entity.GetRaw()).SetFromMatrix(glm::inverse(parentWorld) * world);
        return true;
    }

    bool SceneEntities::DoMove(Entity entity, Entity parent, size_t index)
    {
        if (!DoSetParent(entity, parent))
            return false;

        DoSetSiblingIndex(entity, index);
        return true;
    }

    Entity SceneEntities::FindEntity(EntityID id)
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

    Entity SceneEntities::GetEntity(entt::entity handle)
    {
        return { handle, this };
    }

    glm::mat4 SceneEntities::ComputeWorldMatrix(Entity entity)
    {
        if (!entity)
            return glm::mat4(1.0f);

        const entt::entity parent = Get<RelationshipComponent>(entity.GetRaw()).Parent;
        const glm::mat4 local = Get<TransformComponent>(entity.GetRaw()).GetLocalMatrix();

        return parent == entt::null ? local : ComputeWorldMatrix({ parent, this }) * local;
    }

    void SceneEntities::DoSetSiblingIndex(Entity entity, size_t index)
    {
        std::vector<entt::entity>& siblings = SiblingsOf(entity.GetRaw());

        std::erase(siblings, entity.GetRaw());
        siblings.insert(siblings.begin() + static_cast<std::ptrdiff_t>(std::min(index, siblings.size())), entity.GetRaw());
    }

    size_t SceneEntities::GetSiblingIndex(Entity entity)
    {
        const std::vector<entt::entity>& siblings = SiblingsOf(entity.GetRaw());
        return static_cast<size_t>(std::ranges::find(siblings, entity.GetRaw()) - siblings.begin());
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
