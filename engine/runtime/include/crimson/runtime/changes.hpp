#pragma once
#include <concepts>
#include <ranges>
#include <span>
#include <vector>

#include <entt/entity/registry.hpp>

#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/components.hpp"
#include "crimson/scene/derived_components.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/scene_entities.hpp"

namespace crimson
{
    // Any component but the parent, which the scopes are kept with: a system could hear of a new one before they do. Moving to
    // another part of the scene is told as leaving the one and coming into the other.
    template <typename T>
    concept TrackedComponent = AuthoredComponent<T> || DerivedComponent<T> || std::same_as<T, IdComponent> ||
        std::same_as<T, SceneInstanceComponent> || std::same_as<T, InstancedComponent>;

    // The entities behind a Changes, as a ChangeTracker sorted them
    struct ChangedEntities
    {
        std::vector<entt::entity> Added;
        std::vector<entt::entity> Changed;
        std::vector<entt::entity> Removed;
    };

    // As a parameter of a system, what is new of a component in its part of the scene since it last ran, so what it wrote itself
    // is in here the next time:
    //
    //   void SyncBodies(const Changes<BodyComponent>& bodies, Physics& physics);
    //
    // Its entities are to be read. A system that writes to one asks for its ScenePart too (ScenePart::GetEntity).
    template <TrackedComponent T>
    class Changes
    {
    public:
        using Component = T;

        Changes(const SceneEntities& entities, const ChangedEntities& changed) : m_entities(entities), m_changed(changed) {}

        // The ones that lost it, were destroyed or left the part. They may not exist any more, so they are only keys, to find
        // what was kept for them. One that got it again is in Added too, so go through these first.
        [[nodiscard]] std::span<const entt::entity> Removed() const { return m_changed.Removed; }

        // The ones that got it or came into the part, which the first time is all of them
        [[nodiscard]] auto Added() const { return ThatHaveIt(m_changed.Added); }

        // The ones that had it already, and where it was written, however often
        [[nodiscard]] auto Changed() const { return ThatHaveIt(m_changed.Changed); }
    private:
        // Without those that lost it while the reader went through them
        [[nodiscard]] auto ThatHaveIt(const std::vector<entt::entity>& handles) const
        {
            return handles
                | std::views::transform([&entities = m_entities](entt::entity handle) { return entities.GetEntity(handle); })
                | std::views::filter([](ConstEntity entity) { return entity && entity.Has<T>(); });
        }
    private:
        const SceneEntities& m_entities;
        const ChangedEntities& m_changed;
    };
}
