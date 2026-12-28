#pragma once
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

#include <entt/entity/registry.hpp>

#include "crimson/runtime/change_tracker.hpp"
#include "crimson/runtime/scene_part.hpp"
#include "crimson/runtime/scope.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/scene_entities.hpp"

namespace crimson
{
    class System;

    // One for each component whose Changes a system asks for
    using SystemTrackers = std::vector<std::unique_ptr<ChangeTracker>>;

    struct SystemRun;

    // What one run has of one kind of event (see EventQueue)
    class EventInbox
    {
    public:
        virtual ~EventInbox() = default;

        // Makes what was sent since the last time what the run goes through
        virtual void TakeNew() = 0;

        // Whether what is about these entities is for the run: one of them is in its part, or was when the run last heard of it
        // and is destroyed by now. The engine's hears everything.
        [[nodiscard]] bool Hear(const SystemRun& run, std::span<const ConstEntity> about);

        void ForgetDestroyed();
    private:
        std::unordered_map<entt::entity, ConstEntity> m_known; // of the run's part, that it has heard about
    };

    // A system that is on in one scope
    struct SystemRun
    {
        const System& What;
        const Scope& In;
        const SceneEntities& Entities;
        ScenePart Part;

        std::shared_ptr<SystemTrackers> Trackers;                     // of the system, which its runs in other scopes share
        std::unordered_map<entt::id_type, ChangeReader> Readers = {}; // what is new for this one, by the component's entt::type_hash

        // By the event's entt::type_hash
        std::unordered_map<entt::id_type, std::shared_ptr<EventInbox>> Inboxes = {};

        bool Waits = false; // for a missing service, while what is new still adds up

        // Whether a scope above has the same system on, which then runs and not this one
        [[nodiscard]] bool IsCovered() const;

        // Whether it is in the engine's scope, whose part is the whole scene
        [[nodiscard]] bool IsOfWholeScene() const;
    };
}
