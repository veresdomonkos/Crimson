#pragma once
#include <memory>
#include <unordered_map>
#include <vector>

#include <entt/entity/registry.hpp>

#include "crimson/runtime/change_tracker.hpp"
#include "crimson/runtime/scene_part.hpp"
#include "crimson/runtime/scope.hpp"
#include "crimson/scene/scene_entities.hpp"

namespace crimson
{
    class System;

    // One for each component whose Changes a system asks for
    using SystemTrackers = std::vector<std::unique_ptr<ChangeTracker>>;

    // A system that is on in one scope
    struct SystemRun
    {
        const System& What;
        const Scope& In;
        const SceneEntities& Entities;
        ScenePart Part;

        std::shared_ptr<SystemTrackers> Trackers;                     // of the system, which its runs in other scopes share
        std::unordered_map<entt::id_type, ChangeReader> Readers = {}; // what is new for this one, by the component's entt::type_hash

        bool Waits = false; // for a missing service, while what is new still adds up
    };
}
