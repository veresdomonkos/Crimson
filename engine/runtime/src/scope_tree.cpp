#include "scope_tree.hpp"

#include <algorithm>
#include <cassert>
#include <iterator>
#include <span>
#include <utility>

#include "crimson/runtime/game.hpp"
#include "crimson/scene/components.hpp"
#include "crimson/scene/entity.hpp"

namespace crimson
{
    ScopeTree::ScopeTree(Game& game, SceneEntities& entities)
        : m_game(game), m_entities(entities), m_engine(game, nullptr, entities.GetRoot().GetRaw())
    {
        m_entities.Follow<RelationshipComponent>(*this);
    }

    ScopeTree::~ScopeTree()
    {
        m_entities.Unfollow<RelationshipComponent>(*this);
    }

    Scope& ScopeTree::Add(entt::entity top)
    {
        Scope& above = ScopeOf(top);
        assert(above.m_top != top && "An entity has one scope");

        std::unique_ptr<Scope> made(new Scope(m_game, &above, top)); // which make_unique can't, as only a tree makes scopes
        Scope& scope = *made;

        Link(std::move(made), above);
        PutSubtreeIn(top, scope);
        return scope;
    }

    Scope& ScopeTree::ScopeOf(entt::entity entity)
    {
        return m_places.contains(entity) ? *m_places.get(entity).Nearest : m_engine;
    }

    bool ScopeTree::IsWithin(entt::entity entity, const Scope& scope)
    {
        const Scope* at = &ScopeOf(entity);
        while (at && at != &scope)
            at = at->m_above;

        return at != nullptr;
    }

    std::vector<entt::entity> ScopeTree::List(const Scope& scope, const entt::sparse_set& component)
    {
        const std::span having(component.data(), component.size());
        if (&scope == &m_engine)
            return { having.begin(), having.end() };

        std::vector<entt::entity> list;

        if (CountEntities(scope) < having.size())
            AddEntities(scope, list);
        else
            std::ranges::copy_if(having, std::back_inserter(list), [&](entt::entity entity) { return IsWithin(entity, scope); });

        return list;
    }

    size_t ScopeTree::CountEntities(const Scope& scope)
    {
        size_t count = scope.m_entities.size();
        for (const std::unique_ptr<Scope>& below : scope.m_below)
            count += CountEntities(*below);

        return count;
    }

    void ScopeTree::AddEntities(const Scope& scope, std::vector<entt::entity>& list)
    {
        list.insert(list.end(), scope.m_entities.begin(), scope.m_entities.end());
        for (const std::unique_ptr<Scope>& below : scope.m_below)
            AddEntities(*below, list);
    }

    void ScopeTree::OnAdded(entt::entity entity)
    {
        PutIn(entity, ScopeOf(m_entities.Get<RelationshipComponent>(entity).Parent));
    }

    void ScopeTree::OnChanged(entt::entity entity)
    {
        Scope& scope = ScopeOf(entity);
        const Scope* before = scope.m_top == entity ? scope.m_above : &scope;
        Scope& now = ScopeOf(m_entities.Get<RelationshipComponent>(entity).Parent);

        if (before == &now)
            return;

        PutSubtreeIn(entity, now);
        m_game.OnMoved(entity);
    }

    void ScopeTree::OnRemoved(entt::entity entity)
    {
        assert(entity != m_engine.m_top && "The scene of a Game can't be cleared or opened again");

        Scope& scope = ScopeOf(entity);
        TakeOut(entity);

        if (scope.m_top == entity)
            m_game.OnGone(Unlink(scope));
    }

    void ScopeTree::PutIn(entt::entity entity, Scope& scope)
    {
        if (&scope == &m_engine)
            return;

        m_places.emplace(entity, Place{ &scope, static_cast<uint32_t>(scope.m_entities.size()) });
        scope.m_entities.push_back(entity);
    }

    void ScopeTree::TakeOut(entt::entity entity)
    {
        if (!m_places.contains(entity))
            return;

        // The last one of the list takes its place
        const Place place = m_places.get(entity);
        std::vector<entt::entity>& list = place.Nearest->m_entities;
        m_places.get(list.back()).Index = place.Index;
        list[place.Index] = list.back();

        list.pop_back();
        m_places.erase(entity);
    }

    void ScopeTree::PutSubtreeIn(entt::entity entity, Scope& scope)
    {
        if (Scope& own = ScopeOf(entity); own.m_top == entity)
        {
            Link(Unlink(own), scope);
            return;
        }

        TakeOut(entity);
        PutIn(entity, scope);

        for (const entt::entity child : m_entities.Get<RelationshipComponent>(entity).Children)
            PutSubtreeIn(child, scope);
    }

    void ScopeTree::Link(std::unique_ptr<Scope> scope, Scope& above)
    {
        scope->m_above = &above;
        above.m_below.push_back(std::move(scope));
    }

    std::unique_ptr<Scope> ScopeTree::Unlink(Scope& scope)
    {
        std::vector<std::unique_ptr<Scope>>& siblings = scope.m_above->m_below;
        const auto place = std::ranges::find(siblings, &scope, &std::unique_ptr<Scope>::get);

        std::unique_ptr<Scope> unlinked = std::move(*place);
        siblings.erase(place);
        return unlinked;
    }
}
