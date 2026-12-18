#include "crimson/scene/scene_entities.hpp"

#include <algorithm>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>

#include "crimson/scene/entity.hpp"

namespace crimson
{
    Entity SceneEntities::Create(std::string name, EntityID id, Entity parent)
    {
        const entt::entity handle = m_registry.create();

        m_registry.emplace<NameComponent>(handle, std::move(name), true, id);
        m_registry.emplace<TransformComponent>(handle);
        m_registry.emplace<RelationshipComponent>(handle);

        Attach(handle, parent ? parent.GetHandle() : entt::null);
        return { handle, this };
    }

    void SceneEntities::Destroy(Entity entity)
    {
        if (!entity)
            return;

        // Each child removes itself from this list, so it needs a copy
        const std::vector<entt::entity> children = entity.GetComponent<RelationshipComponent>().Children;
        for (const entt::entity child : children)
            Destroy({ child, this });

        Detach(entity.GetHandle());
        m_registry.destroy(entity.GetHandle());
    }

    void SceneEntities::Clear()
    {
        m_registry.clear();
        m_roots.clear();
    }

    bool SceneEntities::SetParent(Entity entity, Entity parent)
    {
        // A stale handle must not reach the registry, where it would act on whatever entity now holds its slot
        if (!entity || (parent.GetHandle() != entt::null && !parent))
            return false;

        const entt::entity newParent = parent ? parent.GetHandle() : entt::null;

        for (entt::entity ancestor = newParent; ancestor != entt::null; ancestor = m_registry.get<RelationshipComponent>(ancestor).Parent)
        {
            if (ancestor == entity.GetHandle())
                return false;
        }

        if (entity.GetComponent<RelationshipComponent>().Parent == newParent)
            return true;

        const glm::mat4 world = ComputeWorldMatrix(entity);
        const glm::mat4 parentWorld = ComputeWorldMatrix(parent);

        Detach(entity.GetHandle());
        Attach(entity.GetHandle(), newParent);

        entity.GetComponent<TransformComponent>().SetFromMatrix(glm::inverse(parentWorld) * world);
        return true;
    }

    bool SceneEntities::Move(Entity entity, Entity parent, size_t index)
    {
        if (!SetParent(entity, parent))
            return false;

        SetSiblingIndex(entity, index);
        return true;
    }

    Entity SceneEntities::FindEntity(EntityID id)
    {
        // An unset id would match any entity that has none
        if (!id)
            return {};

        for (const auto [handle, name] : m_registry.view<NameComponent>(entt::exclude<InstancedComponent>).each())
        {
            if (name.Id == id)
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

        const entt::entity parent = entity.GetComponent<RelationshipComponent>().Parent;
        const glm::mat4 local = entity.GetComponent<TransformComponent>().GetLocalMatrix();

        return parent == entt::null ? local : ComputeWorldMatrix({ parent, this }) * local;
    }

    void SceneEntities::SetSiblingIndex(Entity entity, size_t index)
    {
        std::vector<entt::entity>& siblings = SiblingsOf(entity.GetHandle());

        std::erase(siblings, entity.GetHandle());
        siblings.insert(siblings.begin() + static_cast<std::ptrdiff_t>(std::min(index, siblings.size())), entity.GetHandle());
    }

    size_t SceneEntities::GetSiblingIndex(Entity entity)
    {
        const std::vector<entt::entity>& siblings = SiblingsOf(entity.GetHandle());
        return static_cast<size_t>(std::ranges::find(siblings, entity.GetHandle()) - siblings.begin());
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
