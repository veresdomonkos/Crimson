#include "crimson/runtime/scene_part.hpp"

#include <cassert>
#include <utility>

#include "crimson/runtime/scope.hpp"
#include "scope_tree.hpp"

namespace crimson
{
    Entity ScenePart::Top()
    {
        return m_entities.GetEntity(m_scope.Top());
    }

    ConstEntity ScenePart::Top() const
    {
        return std::as_const(m_entities).GetEntity(m_scope.Top());
    }

    bool ScenePart::Contains(ConstEntity entity) const
    {
        return entity && entity.GetEntities() == &m_entities && m_scopes.IsWithin(entity.GetRaw(), m_scope);
    }

    Entity ScenePart::GetEntity(ConstEntity entity)
    {
        assert((!entity || Contains(entity)) && "A system only writes to entities of its part of the scene");
        return m_entities.GetEntity(entity.GetRaw());
    }

    Entity ScenePart::CreateEntity(ConstEntity parent)
    {
        assert(Contains(parent) && "A system only makes entities in its part of the scene");
        return m_entities.Create(EntityID::Generate(), parent);
    }

    Entity ScenePart::CreateEntity(std::string name, ConstEntity parent)
    {
        assert(Contains(parent) && "A system only makes entities in its part of the scene");
        return m_entities.Create(std::move(name), EntityID::Generate(), parent);
    }

    bool ScenePart::SetParent(ConstEntity entity, ConstEntity parent)
    {
        assert((!entity || Contains(entity)) && (!parent || Contains(parent)) && "A system only moves entities within its part of the scene");
        return m_entities.SetParent(entity, parent);
    }

    void ScenePart::DestroyEntity(ConstEntity entity)
    {
        assert((!entity || Contains(entity)) && "A system only destroys entities of its part of the scene");
        m_entities.Destroy(entity);
    }

    TransformComponent ScenePart::ToLocal(ConstEntity entity, const glm::mat4& world) const
    {
        return m_entities.ToLocal(entity, world);
    }

    std::vector<entt::entity> ScenePart::List(const entt::sparse_set* component) const
    {
        return component ? m_scopes.List(m_scope, *component) : std::vector<entt::entity>{};
    }
}
