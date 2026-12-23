#pragma once
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include <entt/entity/registry.hpp>

#include "crimson/runtime/changes.hpp"
#include "crimson/scene/scene_entities.hpp"

namespace crimson
{
    class ScopeTree;
    class System;
    struct SystemRun;

    // What one run of a system has of the changes of one component
    struct ChangeReader
    {
        ChangedEntities New; // what was new when it last ran

        // Since then
        std::vector<entt::entity> Noted; // added or changed, as its record says, and in here twice if it left and came back
        std::vector<entt::entity> Left;
    };

    // Follows a component for a system, and notes what is new of it for the run whose part of the scene the entity is in. All
    // runs of the system share it, so a write costs the same however many scopes have the system on.
    class ChangeTracker
    {
    public:
        virtual ~ChangeTracker() = default;

        ChangeTracker(const ChangeTracker&) = delete;
        ChangeTracker& operator=(const ChangeTracker&) = delete;

        // Finds who reads the changes of the entity and of what is under it, now that this may be another run
        void FindReaders(entt::entity entity);

        // Gives the run what is new since the last time, in its Readers
        void Update(SystemRun& run);

        // As a ComponentFollower
        void OnAdded(entt::entity entity);
        void OnChanged(entt::entity entity);
        void OnRemoved(entt::entity entity);
    protected:
        ChangeTracker(SceneEntities& entities, ScopeTree& scopes, const System& system, entt::id_type component)
            : m_entities(entities), m_scopes(scopes), m_system(system), m_component(component) {}

        // What is new of a derived component is only announced when it is brought up to date
        virtual void BringUpToDate() = 0;

        SceneEntities& m_entities;
    private:
        enum class News : uint8_t { None, Added, Changed };

        // Of an entity that has the component
        struct Record
        {
            ChangeReader* Reader = nullptr; // null where the system isn't on
            News Unread = News::None;
        };

        [[nodiscard]] ChangeReader* ReaderOf(entt::entity entity);
        void GiveTo(ChangeReader* reader, entt::entity entity, Record& record);
    private:
        ScopeTree& m_scopes;
        const System& m_system;
        entt::id_type m_component; // its entt::type_hash
        entt::storage<Record> m_records;
    };

    // What needs the component's C++ type
    template <TrackedComponent T>
    class ComponentTracker final : public ChangeTracker
    {
    public:
        // What has the component already is added
        ComponentTracker(SceneEntities& entities, ScopeTree& scopes, const System& system)
            : ChangeTracker(entities, scopes, system, entt::type_hash<T>::value())
        {
            // Made before it follows: this brings a derived component up to date, which announces entities it doesn't know yet
            const auto existing = std::as_const(m_entities).template View<T>();
            m_entities.template Follow<T>(*this);

            for (const entt::entity entity : existing)
                OnAdded(entity);
        }

        static std::unique_ptr<ChangeTracker> Make(SceneEntities& entities, ScopeTree& scopes, const System& system)
        {
            return std::make_unique<ComponentTracker>(entities, scopes, system);
        }

        ~ComponentTracker() override { m_entities.template Unfollow<T>(*this); }
    private:
        void BringUpToDate() override { static_cast<void>(std::as_const(m_entities).template View<T>()); }
    };
}
