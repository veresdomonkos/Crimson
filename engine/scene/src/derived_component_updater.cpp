#include "crimson/scene/derived_component_updater.hpp"

#include <cassert>
#include <thread>

#include <glm/glm.hpp>

#include "crimson/scene/components.hpp"

namespace crimson
{
    // m_changed has to be the registry's first pool. An entity that is destroyed leaves the pools from the last to the first,
    // and losing its InactiveComponent notes it, which m_changed has to forget after that. Destroying a range of entities at
    // once goes the other way.
    DerivedComponentUpdater::DerivedComponentUpdater(entt::registry& registry)
        : m_changed(&registry.storage<entt::reactive>()),
          m_worlds(&registry.storage<WorldTransformComponent>()),
          m_inactive(&registry.storage<InactiveInHierarchyComponent>())
    {
        // The order of children isn't announced, as no transform follows from it
        m_changed->on_construct<TransformComponent>().on_update<TransformComponent>()
            .on_update<RelationshipComponent>()
            .on_construct<InactiveComponent>().on_destroy<InactiveComponent>();
    }

    void DerivedComponentUpdater::Update(const entt::registry& registry) const
    {
        if (m_changed->empty())
            return;

        assert(std::this_thread::get_id() == m_thread && "Only the scene's own thread updates world transforms");

        for (const entt::entity handle : *m_changed)
        {
            // Otherwise it is updated with that ancestor
            if (!HasChangedAncestor(registry, handle))
                UpdateSubtree(registry, handle);
        }

        m_changed->clear();
    }

    void DerivedComponentUpdater::UpdateSubtree(const entt::registry& registry, entt::entity handle) const
    {
        const RelationshipComponent& relationship = registry.get<RelationshipComponent>(handle);
        const entt::entity parent = relationship.Parent;

        glm::mat4 world = registry.get<TransformComponent>(handle).GetLocalMatrix();
        bool inactive = registry.all_of<InactiveComponent>(handle);

        if (parent != entt::null)
        {
            world = m_worlds->get(parent).Matrix * world;
            inactive = inactive || m_inactive->contains(parent);
        }

        if (!inactive)
            m_inactive->remove(handle);
        else if (!m_inactive->contains(handle))
            m_inactive->emplace(handle);

        // Announced also when only the active state changed, so whoever follows the world transforms hears of both
        m_worlds->patch(handle, [&](WorldTransformComponent& component) { component.Matrix = world; });

        for (const entt::entity child : relationship.Children)
            UpdateSubtree(registry, child);
    }

    bool DerivedComponentUpdater::HasChangedAncestor(const entt::registry& registry, entt::entity handle) const
    {
        for (entt::entity ancestor = registry.get<RelationshipComponent>(handle).Parent; ancestor != entt::null;
            ancestor = registry.get<RelationshipComponent>(ancestor).Parent)
        {
            if (m_changed->contains(ancestor))
                return true;
        }

        return false;
    }
}
