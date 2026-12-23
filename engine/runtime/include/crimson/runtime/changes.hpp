#pragma once
#include <concepts>
#include <cstdint>
#include <functional>
#include <memory>
#include <ranges>
#include <span>
#include <utility>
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

    // What is new of one component since its reader last looked, in the reader's part of the scene. A ChangeTracker fills it.
    class ComponentChanges
    {
    public:
        virtual ~ComponentChanges() = default;

        // The ones that lost it, were destroyed or left the part. They may not exist any more, so they are only keys, to find
        // what was kept for them. One that got it again is in Added too, so go through these first.
        [[nodiscard]] std::span<const entt::entity> Removed() const { return m_removed; }
    protected:
        std::vector<entt::entity> m_added;
        std::vector<entt::entity> m_changed;
    private:
        friend class ChangeTracker;

        std::vector<entt::entity> m_removed;

        // For the next time
        std::vector<entt::entity> m_noted; // added or changed, as its record says, and in here twice if it left and came back
        std::vector<entt::entity> m_left;
    };

    // As a parameter of a system, what is new since the system last ran, so what it wrote itself is in here the next time:
    //
    //   void SyncBodies(const Changes<BodyComponent>& bodies, Physics& physics);
    //
    // Its entities are to be read. A system that writes to one asks for its ScenePart too (ScenePart::GetEntity).
    template <TrackedComponent T>
    class Changes final : public ComponentChanges
    {
    public:
        explicit Changes(const SceneEntities& entities) : m_entities(entities) {}

        // The ones that got it or came into the part, which the first time is all of them
        [[nodiscard]] auto Added() const { return ThatHaveIt(m_added); }

        // The ones that had it already, and where it was written, however often
        [[nodiscard]] auto Changed() const { return ThatHaveIt(m_changed); }
    private:
        // Without those that lost it while the reader went through them
        [[nodiscard]] auto ThatHaveIt(const std::vector<entt::entity>& handles) const
        {
            return handles
                | std::views::transform([&entities = m_entities](entt::entity handle) { return entities.GetEntity(handle); })
                | std::views::filter([](ConstEntity entity) { return entity && entity.Has<T>(); });
        }

        const SceneEntities& m_entities;
    };

    class ChangeTracker;

    // What tracking a component needs of its C++ type
    struct TrackedType
    {
        void (*Follow)(SceneEntities& entities, ChangeTracker& tracker);
        void (*Unfollow)(SceneEntities& entities, ChangeTracker& tracker);
        void (*BringUpToDate)(const SceneEntities& entities);
        std::unique_ptr<ComponentChanges> (*MakeChanges)(const SceneEntities& entities);
    };

    // Follows one component, and notes what is new of it for whoever reads its changes. Any number of readers share one, as long
    // as an entity is in the part of only one of them at a time, so a write costs the same however many there are.
    class ChangeTracker
    {
    public:
        // Gives whose changes an entity is in now, or null
        using FindReader = std::function<ComponentChanges*(entt::entity entity)>;

        // What has the component already is added
        ChangeTracker(SceneEntities& entities, const TrackedType& type, FindReader findReader);
        ~ChangeTracker();

        ChangeTracker(const ChangeTracker&) = delete;
        ChangeTracker& operator=(const ChangeTracker&) = delete;

        // Finds whose changes the entity and what is under it are in, now that this may be someone else
        void FindReaders(entt::entity entity);

        // Makes the changes what is new since they were last taken
        void Take(ComponentChanges& changes);

        // As a ComponentFollower
        void OnAdded(entt::entity entity);
        void OnChanged(entt::entity entity);
        void OnRemoved(entt::entity entity);
    private:
        enum class News : uint8_t { None, Added, Changed };

        // Of an entity that has the component
        struct Record
        {
            ComponentChanges* Reader = nullptr;
            News Unread = News::None;
        };

        void GiveTo(ComponentChanges* reader, entt::entity entity, Record& record);
    private:
        SceneEntities& m_entities;
        TrackedType m_type;
        FindReader m_findReader;
        entt::storage<Record> m_records;
    };

    template <TrackedComponent T>
    inline constexpr TrackedType kTrackedType{
        .Follow = [](SceneEntities& entities, ChangeTracker& tracker)
        {
            // Made before it follows: this brings a derived component up to date, which announces entities it doesn't know yet
            const auto existing = std::as_const(entities).template View<T>();
            entities.template Follow<T>(tracker);

            for (const entt::entity entity : existing)
                tracker.OnAdded(entity);
        },
        .Unfollow = [](SceneEntities& entities, ChangeTracker& tracker) { entities.template Unfollow<T>(tracker); },
        .BringUpToDate = [](const SceneEntities& entities) { static_cast<void>(entities.template View<T>()); },
        .MakeChanges = [](const SceneEntities& entities) -> std::unique_ptr<ComponentChanges> { return std::make_unique<Changes<T>>(entities); }
    };
}
