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

    const std::vector<Scope*>& ScopeTree::InOrder()
    {
        if (m_order.empty())
            AddToOrder(m_engine);

        return m_order;
    }

    void ScopeTree::AddToOrder(Scope& scope)
    {
        scope.m_first = m_order.size();
        m_order.push_back(&scope);

        for (const std::unique_ptr<Scope>& below : scope.m_below)
            AddToOrder(*below);

        scope.m_end = m_order.size();
    }

    bool ScopeTree::IsWithin(entt::entity entity, const Scope& scope)
    {
        InOrder(); // for their numbers
        return m_entities.Valid(scope.m_top) && scope.Covers(ScopeOf(entity));
    }

    std::vector<entt::entity> ScopeTree::List(const Scope& scope, const entt::sparse_set& component)
    {
        if (!m_entities.Valid(scope.m_top))
            return {};

        const std::span having(component.data(), component.size());
        if (&scope == &m_engine)
            return { having.begin(), having.end() };

        const std::span scopes = std::span(InOrder()).subspan(scope.m_first, scope.m_end - scope.m_first);

        size_t inScopes = 0;
        for (const Scope* in : scopes)
        {
            inScopes += in->m_entities.size();
            if (inScopes >= having.size())
                break;
        }

        std::vector<entt::entity> list;

        if (inScopes < having.size())
        {
            list.reserve(inScopes);
            for (const Scope* in : scopes)
                list.insert(list.end(), in->m_entities.begin(), in->m_entities.end());
        }
        else
        {
            std::ranges::copy_if(having, std::back_inserter(list), [&](entt::entity entity) { return scope.Covers(ScopeOf(entity)); });
        }

        return list;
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
        m_order.clear();
    }

    std::unique_ptr<Scope> ScopeTree::Unlink(Scope& scope)
    {
        std::vector<std::unique_ptr<Scope>>& siblings = scope.m_above->m_below;
        const auto place = std::ranges::find(siblings, &scope, &std::unique_ptr<Scope>::get);

        std::unique_ptr<Scope> unlinked = std::move(*place);
        siblings.erase(place);
        m_order.clear();
        return unlinked;
    }
}
