#pragma once
#include <cstddef>
#include <cstdint>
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
        ScopeTree(Game& game, SceneEntities& entities);
        ~ScopeTree();

        ScopeTree(const ScopeTree&) = delete;
        ScopeTree& operator=(const ScopeTree&) = delete;

        // The one at the scene's root
        [[nodiscard]] Scope& Engine() { return m_engine; }

        // For an entity that isn't the top of one
        Scope& Add(entt::entity top);

        [[nodiscard]] Scope& ScopeOf(entt::entity entity);

        // The one of the system that works on the entity, or null
        [[nodiscard]] SystemRun* RunOf(const System& system, entt::entity entity) { return ScopeOf(entity).HighestRun(system); }

        // Whether the entity is in the scope or in one under it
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

        // Of the scope and those under it
        [[nodiscard]] static size_t CountEntities(const Scope& scope);
        static void AddEntities(const Scope& scope, std::vector<entt::entity>& list);

        void PutIn(entt::entity entity, Scope& scope);
        void TakeOut(entt::entity entity);

        // Puts the entity and what is under it in the scope. A scope further down keeps what it has, and is under this one now.
        void PutSubtreeIn(entt::entity entity, Scope& scope);

        void Link(std::unique_ptr<Scope> scope, Scope& above);
        std::unique_ptr<Scope> Unlink(Scope& scope);
    private:
        Game& m_game;
        SceneEntities& m_entities;

        Scope m_engine;
        entt::storage<Place> m_places; // on its own and not in the scene's registry, which an edited scene has too
    };
}
