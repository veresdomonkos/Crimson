#pragma once
#include <memory>
#include <vector>

#include "crimson/runtime/changes.hpp"
#include "crimson/runtime/scene_part.hpp"
#include "crimson/runtime/scope.hpp"
#include "crimson/runtime/system.hpp"

namespace crimson
{
    // A system that is on in one scope
    struct SystemRun
    {
        const System& What;
        const Scope& In;
        ScenePart Part;

        // One for each Changes it asks for: who fills it, which all runs of the system share, and what is new for this one
        const std::vector<std::unique_ptr<ChangeTracker>>& Trackers;
        std::vector<std::unique_ptr<ComponentChanges>> Changes = {};

        std::vector<void*> Arguments = {}; // what the system is called with, as long as nothing in the scopes changes
        bool HasServices = true;           // false while it can't run, though what is new for it still adds up
    };
}
