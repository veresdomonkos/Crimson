#pragma once
#include <thread>

#include <entt/entity/registry.hpp>

#include "crimson/scene/derived_components.hpp"

namespace crimson
{
    // Keeps the derived components of a registry current. It notes the entities that change, and Update works out those and
    // what is under them. It doesn't keep the registry, so that the two can be moved together.
    //
    // The registry's entities have to be destroyed one at a time and not as a range (the constructor says why).
    class DerivedComponentUpdater
    {
    public:
        // For a registry that has no components yet
        explicit DerivedComponentUpdater(entt::registry& registry);

        // Does nothing when nothing changed. Otherwise it has to be on the thread that made this.
        void Update(const entt::registry& registry) const;
    private:
        // The entity and what is under it. Its parent has to be current.
        void UpdateSubtree(const entt::registry& registry, entt::entity handle) const;

        [[nodiscard]] bool HasChangedAncestor(const entt::registry& registry, entt::entity handle) const;
    private:
        // Pools of the registry, which stay where they are when it is moved. They are pointers, as reading a const scene
        // updates them.
        entt::registry::storage_for_type<entt::reactive>* m_changed; // the entities that changed since the last update
        entt::registry::storage_for_type<WorldTransformComponent>* m_worlds;
        entt::registry::storage_for_type<InactiveInHierarchyComponent>* m_inactive;

        std::thread::id m_thread = std::this_thread::get_id();
    };
}
