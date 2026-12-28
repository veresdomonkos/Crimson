#include "scope_tree.hpp"

#include <algorithm>
#include <cassert>
#include <utility>

#include "crimson/scene/components.hpp"
#include "crimson/scene/entity.hpp"

namespace crimson::next
{
    ScopeTree::ScopeTree(SceneEntities& entities, OnMoved onMoved)
        : m_entities(entities), m_onMoved(std::move(onMoved)), m_top(std::make_unique<Container>(nullptr, entities.GetRoot()))
    {
        m_entities.Follow<RelationshipComponent>(*this);
    }

    ScopeTree::~ScopeTree()
    {
        m_entities.Unfollow<RelationshipComponent>(*this);

        const auto depthOf = [](const std::unique_ptr<Container>& scope)
        {
            int depth = 0;
            for (const Container* above = scope->Above(); above; above = above->Above())
                ++depth;
            return depth;
        };

        std::vector<std::pair<int, std::unique_ptr<Container>>> deepestFirst;
        for (auto& [entity, scope] : m_own)
            deepestFirst.emplace_back(-depthOf(scope), std::move(scope));

        std::ranges::sort(deepestFirst, {}, [](const auto& entry) { return std::pair(entry.first, entry.second->Top().GetRaw()); });
        for (auto& [depth, scope] : deepestFirst)
            scope.reset();
    }

    Container* ScopeTree::OwnOf(entt::entity entity) const
    {
        const auto own = m_own.find(entity);
        return own != m_own.end() ? own->second.get() : nullptr;
    }

    Container& ScopeTree::NearestOf(entt::entity entity) const
    {
        return m_nearest.contains(entity) ? *m_nearest.get(entity) : *m_top;
    }

    void ScopeTree::SetNearest(entt::entity entity, Container& scope)
    {
        if (Container* own = OwnOf(entity); own && own != &scope)
        {
            own->SetAbove(scope);
            return;
        }

        m_nearest.remove(entity);
        if (&scope != m_top.get())
            m_nearest.emplace(entity, &scope);

        for (const entt::entity child : m_entities.Get<RelationshipComponent>(entity).Children)
            SetNearest(child, scope);
    }

    void ScopeTree::ForEachUnder(entt::entity entity, const std::function<void(entt::entity)>& visit) const
    {
        visit(entity);
        for (const entt::entity child : m_entities.Get<RelationshipComponent>(entity).Children)
            ForEachUnder(child, visit);
    }

    Container& ScopeTree::Make(entt::entity entity)
    {
        assert(!OwnOf(entity) && "An entity has one scope");

        // The ones above have its entities already, as they did without it
        auto made = std::make_unique<Container>(&NearestOf(entity), m_entities.GetEntity(entity));
        Container& scope = *made;
        m_own.emplace(entity, std::move(made));
        SetNearest(entity, scope);
        return scope;
    }

    void ScopeTree::Remove(entt::entity entity)
    {
        auto own = m_own.extract(entity);
        SetNearest(entity, *own.mapped()->Above());
    }

    void ScopeTree::Forget(const MutAnyPtr& object)
    {
        m_top->Forget(object);
        for (const auto& [entity, scope] : m_own)
            scope->Forget(object);
    }

    void ScopeTree::FreeGone()
    {
        for (std::unique_ptr<Container>& scope : m_gone)
            scope.reset();

        m_gone.clear();
    }

    void ScopeTree::OnAdded(entt::entity entity)
    {
        Container& scope = NearestOf(m_entities.Get<RelationshipComponent>(entity).Parent);
        if (&scope == m_top.get())
            return;

        m_nearest.emplace(entity, &scope);
        scope.Enter(entity);
    }

    void ScopeTree::OnChanged(entt::entity entity)
    {
        const Container* own = OwnOf(entity);
        Container& before = own ? *own->Above() : NearestOf(entity);
        Container& now = NearestOf(m_entities.Get<RelationshipComponent>(entity).Parent);
        if (&before == &now)
            return;

        ForEachUnder(entity, [&](entt::entity under) { before.Leave(under); });
        SetNearest(entity, now);
        ForEachUnder(entity, [&](entt::entity under) { now.Enter(under); });

        m_onMoved(entity);
    }

    void ScopeTree::OnRemoved(entt::entity entity)
    {
        assert(entity != m_top->Top().GetRaw() && "The scene of a Game can't be cleared or opened again");

        NearestOf(entity).Leave(entity);
        m_nearest.remove(entity);

        if (auto own = m_own.extract(entity))
            m_gone.push_back(std::move(own.mapped()));
    }
}
