#pragma once
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

#include <entt/entity/registry.hpp>

#include "crimson/game/running_scope.hpp"
#include "crimson/scene/scene_entities.hpp"

namespace crimson
{
    // The scopes of a running scene, and which of them each entity is in: the nearest one at or above it. It follows the hierarchy,
    // so that is right the moment an entity is made or moved.
    class ScopeTree
    {
    public:
        // Told when an entity moves, with all that is under it, which can be in another scope then
        using OnMoved = std::function<void(entt::entity entity)>;

        ScopeTree(SceneEntities& entities, OnMoved onMoved);

        // The deepest first, and the one of the whole scene last
        ~ScopeTree();

        ScopeTree(const ScopeTree&) = delete;
        ScopeTree& operator=(const ScopeTree&) = delete;

        // The one of the whole scene, at its root
        [[nodiscard]] RunningScope& Top() { return *m_top; }

        [[nodiscard]] RunningScope& NearestOf(entt::entity entity) const;

        // What the entity's own scope was made from. Null if it has none, which the top one isn't counted as.
        [[nodiscard]] const Scope* MadeFrom(entt::entity entity) const;

        // For an entity that doesn't have one, with all that is under it
        RunningScope& Make(entt::entity entity, const Scope& from);

        // What was in it is in the one above then. Returns it, as its objects can still be in use.
        [[nodiscard]] std::unique_ptr<RunningScope> Remove(entt::entity entity);

        // Whether any scope has the object
        [[nodiscard]] bool Has(const MutAnyPtr& object) const;

        // Lets go of what is someone else's in every scope
        void Forget(const MutAnyPtr& object);

        // Frees the scopes whose entities are gone, which are kept until then, as they can be in use while an entity goes
        void FreeGone();

        // As a ComponentFollower of the RelationshipComponent
        void OnAdded(entt::entity entity);
        void OnChanged(entt::entity entity);
        void OnRemoved(entt::entity entity);
    private:
        [[nodiscard]] RunningScope* OwnOf(entt::entity entity) const;

        // For the entity and what is under it, down to the entities with a scope of their own, whose scopes are under it then
        void SetNearest(entt::entity entity, RunningScope& scope);

        // Calls it with the entity and all that is under it
        void ForEachUnder(entt::entity entity, const std::function<void(entt::entity)>& visit) const;
    private:
        SceneEntities& m_entities;
        OnMoved m_onMoved;

        std::unique_ptr<RunningScope> m_top;
        std::unordered_map<entt::entity, std::unique_ptr<RunningScope>> m_own;
        std::vector<std::unique_ptr<RunningScope>> m_gone; // in the order they went, which is the deepest first

        entt::storage<RunningScope*> m_nearest; // of the entities that are in another one than the top one
    };
}
