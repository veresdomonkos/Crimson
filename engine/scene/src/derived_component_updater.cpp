#include "crimson/scene/derived_component_updater.hpp"

#include <cassert>
#include <thread>

#include <glm/glm.hpp>

#include "crimson/scene/components.hpp"
#include "crimson/scene/derived_components.hpp"

namespace crimson
{
    // The entity and what is under it. Its parent has to be current.
    static void UpdateSubtree(entt::registry& registry, entt::entity handle)
    {
        const RelationshipComponent& relationship = registry.get<RelationshipComponent>(handle);
        const entt::entity parent = relationship.Parent;

        glm::mat4 world = registry.get<TransformComponent>(handle).GetLocalMatrix();
        bool inactive = registry.all_of<InactiveComponent>(handle);

        if (parent != entt::null)
        {
            world = registry.get<WorldTransformComponent>(parent).Matrix * world;
            inactive = inactive || registry.all_of<InactiveInHierarchyComponent>(parent);
        }

        if (!inactive)
            registry.remove<InactiveInHierarchyComponent>(handle);
        else if (!registry.all_of<InactiveInHierarchyComponent>(handle))
            registry.emplace<InactiveInHierarchyComponent>(handle);

        // Announced also when only the active state changed, so whoever follows the world transforms hears of both
        registry.patch<WorldTransformComponent>(handle, [&](WorldTransformComponent& component) { component.Matrix = world; });

        for (const entt::entity child : relationship.Children)
            UpdateSubtree(registry, child);
    }

    // An entity that is destroyed leaves the registry's pools from the last to the first, so the first two are made here:
    // - m_changed, as losing its InactiveComponent notes the entity, which m_changed has to forget after that
    // - the RelationshipComponent's, for whoever follows the entities to know where one is until it has lost everything else
    // Destroying a range of entities at once goes the other way.
    DerivedComponentUpdater::DerivedComponentUpdater(entt::registry& registry)
        : m_changed(&registry.storage<entt::reactive>())
    {
        // The order of children isn't announced, as no transform follows from it
        m_changed->on_update<RelationshipComponent>()
            .on_construct<TransformComponent>().on_update<TransformComponent>()
            .on_construct<InactiveComponent>().on_destroy<InactiveComponent>();
    }

    void DerivedComponentUpdater::Update() const
    {
        if (m_changed->empty())
            return;

        assert(std::this_thread::get_id() == m_thread && "Only the scene's own thread updates world transforms");

        entt::registry& registry = m_changed->registry();
        for (const entt::entity handle : *m_changed)
        {
            // Otherwise it is updated with that ancestor
            if (!HasChangedAncestor(registry, handle))
                UpdateSubtree(registry, handle);
        }

        m_changed->clear();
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
