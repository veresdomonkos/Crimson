#include "scope_tree.hpp"

#include <algorithm>
#include <cassert>
#include <utility>

#include "crimson/scene/components.hpp"
#include "crimson/scene/entity.hpp"

namespace crimson
{
    ScopeTree::ScopeTree(SceneEntities& entities, OnMoved onMoved)
        : m_entities(entities), m_onMoved(std::move(onMoved)), m_top(std::make_unique<RunningScope>(nullptr, entities.GetRoot()))
    {
        m_entities.Follow<RelationshipComponent>(*this);
    }

    ScopeTree::~ScopeTree()
    {
        m_entities.Unfollow<RelationshipComponent>(*this);

        const auto depthOf = [](const std::unique_ptr<RunningScope>& scope)
        {
            int depth = 0;
            for (const RunningScope* above = scope->Above(); above; above = above->Above())
                ++depth;
            return depth;
        };

        std::vector<std::pair<int, std::unique_ptr<RunningScope>>> deepestFirst;
        for (auto& [entity, scope] : m_own)
            deepestFirst.emplace_back(-depthOf(scope), std::move(scope));

        std::ranges::sort(deepestFirst, {}, [](const auto& entry) { return std::pair(entry.first, entry.second->Top().GetRaw()); });
        for (auto& [depth, scope] : deepestFirst)
            scope.reset();
    }

    RunningScope* ScopeTree::OwnOf(entt::entity entity) const
    {
        const auto own = m_own.find(entity);
        return own != m_own.end() ? own->second.get() : nullptr;
    }

    RunningScope& ScopeTree::NearestOf(entt::entity entity) const
    {
        return m_nearest.contains(entity) ? *m_nearest.get(entity) : *m_top;
    }

    void ScopeTree::SetNearest(entt::entity entity, RunningScope& scope)
    {
        if (RunningScope* own = OwnOf(entity); own && own != &scope)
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

    const Scope* ScopeTree::MadeFrom(entt::entity entity) const
    {
        const RunningScope* own = OwnOf(entity);
        return own ? own->From() : nullptr;
    }

    RunningScope& ScopeTree::Make(entt::entity entity, const Scope& from)
    {
        assert(!OwnOf(entity) && "An entity has one scope");

        // The ones above have its entities already, as they did without it
        auto made = std::make_unique<RunningScope>(&NearestOf(entity), m_entities.GetEntity(entity), &from);
        RunningScope& scope = *made;
        m_own.emplace(entity, std::move(made));
        SetNearest(entity, scope);
        return scope;
    }

    std::unique_ptr<RunningScope> ScopeTree::Remove(entt::entity entity)
    {
        std::unique_ptr<RunningScope> own = std::move(m_own.extract(entity).mapped());
        SetNearest(entity, *own->Above());
        return own;
    }

    bool ScopeTree::Has(const MutAnyPtr& object) const
    {
        const auto has = [&](const RunningScope& scope) { return std::ranges::contains(scope.Objects(), object, &Injectable::Object); };
        return has(*m_top) || std::ranges::any_of(m_own, [&](const auto& own) { return has(*own.second); });
    }

    void ScopeTree::Forget(const MutAnyPtr& object)
    {
        m_top->Forget(object);
        for (const auto& [entity, scope] : m_own)
            scope->Forget(object);
    }

    void ScopeTree::FreeGone()
    {
        for (std::unique_ptr<RunningScope>& scope : m_gone)
            scope.reset();

        m_gone.clear();
    }

    void ScopeTree::OnAdded(entt::entity entity)
    {
        RunningScope& scope = NearestOf(m_entities.Get<RelationshipComponent>(entity).Parent);
        if (&scope == m_top.get())
            return;

        m_nearest.emplace(entity, &scope);
        scope.Enter(entity);
    }

    void ScopeTree::OnChanged(entt::entity entity)
    {
        const RunningScope* own = OwnOf(entity);
        RunningScope& before = own ? *own->Above() : NearestOf(entity);
        RunningScope& now = NearestOf(m_entities.Get<RelationshipComponent>(entity).Parent);

        // Also within a scope, as what it was under can have come there in the same round
        m_onMoved(entity);
        if (&before == &now)
            return;

        ForEachUnder(entity, [&](entt::entity under) { before.Leave(under); });
        SetNearest(entity, now);
        ForEachUnder(entity, [&](entt::entity under) { now.Enter(under); });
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
