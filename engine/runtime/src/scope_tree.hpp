#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include <entt/entity/registry.hpp>

#include "crimson/runtime/scope.hpp"
#include "crimson/scene/scene_entities.hpp"

namespace crimson
{
    class Game;

    // The scopes of a game, and which of them each entity is in: the nearest one at or above it. It follows the hierarchy, so
    // that is right the moment an entity is made or moved.
    class ScopeTree
    {
    public:
        // Told of an entity that is in another scope now, or whose own scope is under another one, with all that is under it
        using MovedFunction = std::function<void(entt::entity entity)>;

        // Given a scope whose top is being destroyed, when nothing is in it any more
        using GoneFunction = std::function<void(std::unique_ptr<Scope> scope)>;

        ScopeTree(Game& game, SceneEntities& entities, MovedFunction onMoved, GoneFunction onGone);
        ~ScopeTree();

        ScopeTree(const ScopeTree&) = delete;
        ScopeTree& operator=(const ScopeTree&) = delete;

        // The one at the scene's root
        [[nodiscard]] Scope& Engine() { return m_engine; }

        // For an entity that isn't the top of one
        Scope& Add(entt::entity top);

        [[nodiscard]] Scope& ScopeOf(entt::entity entity);

        // Each before those under it, which are in the order they were added. Numbers them too.
        const std::vector<Scope*>& InOrder();

        // Whether the entity is in the scope or in one under it. Nothing is in one that is gone.
        [[nodiscard]] bool IsWithin(entt::entity entity, const Scope& scope);

        // The entities in the scope and those under it to look for the component in: all of them, or only the ones that have it,
        // whichever is less to go through
        [[nodiscard]] std::vector<entt::entity> List(const Scope& scope, const entt::sparse_set& component);

        // As a ComponentFollower of the RelationshipComponent
        void OnAdded(entt::entity entity);
        void OnChanged(entt::entity entity);
        void OnRemoved(entt::entity entity);
    private:
        // Where an entity is that isn't in the engine's scope
        struct Place
        {
            Scope* Nearest;
            uint32_t Index; // in the scope's list
        };

        void PutIn(entt::entity entity, Scope& scope);
        void TakeOut(entt::entity entity);

        // Puts the entity and what is under it in the scope. A scope further down keeps what it has, and is under this one now.
        void PutSubtreeIn(entt::entity entity, Scope& scope);

        void Link(std::unique_ptr<Scope> scope, Scope& above);
        std::unique_ptr<Scope> Unlink(Scope& scope);

        void AddToOrder(Scope& scope);
    private:
        SceneEntities& m_entities;
        MovedFunction m_onMoved;
        GoneFunction m_onGone;

        Scope m_engine;
        entt::storage<Place> m_places; // on its own and not in the scene's registry, which an edited scene has too
        std::vector<Scope*> m_order;   // empty after a scope was linked or unlinked
    };
}
