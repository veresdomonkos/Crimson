#pragma once
#include <thread>

#include <entt/entity/registry.hpp>

namespace crimson
{
    // Keeps the derived components of a registry current. It notes the entities that change, and Update works out those and
    // what is under them.
    //
    // The registry's entities have to be destroyed one at a time and not as a range (the constructor says why).
    class DerivedComponentUpdater
    {
    public:
        // For a registry that has no components yet
        explicit DerivedComponentUpdater(entt::registry& registry);

        // Does nothing when nothing changed. Otherwise it has to be on the thread that made this.
        void Update() const;
    private:
        [[nodiscard]] bool HasChangedAncestor(const entt::registry& registry, entt::entity handle) const;
    private:
        // The entities that changed since the last update. It is a pool of the registry, which stays where it is when the
        // registry is moved, and always knows its registry. It is a pointer, as reading a const scene updates it.
        entt::registry::storage_for_type<entt::reactive>* m_changed;
        std::thread::id m_thread = std::this_thread::get_id();
    };
}
