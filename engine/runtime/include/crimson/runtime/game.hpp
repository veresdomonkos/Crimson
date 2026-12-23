#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

#include "crimson/runtime/changes.hpp"
#include "crimson/runtime/scope.hpp"
#include "crimson/runtime/system.hpp"
#include "crimson/runtime/time.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/scene.hpp"
#include "crimson/types/type_builder.hpp"

namespace crimson
{
    class ScopeTree;

    // In seconds
    struct GameTiming
    {
        double Step = 1.0 / 60.0;

        // A frame that took longer counts as this long, so the steps of a slow one don't make the next one slow too
        double LongestFrame = 0.25;
    };

    // Runs a scene, from Play to Stop: it has the scopes, and runs their systems when a frame passes. It has no window and no
    // clock, so a game and the editor's play mode use it alike.
    //
    // The scene has to outlive it, and can't be cleared, opened again or moved from while there is one. Loading and unloading a
    // part of the scene is CreateSceneInstance and DestroyEntity.
    class Game
    {
    public:
        explicit Game(Scene& scene, GameTiming timing = {});

        // Stops everything, the engine's scope last
        ~Game();

        Game(const Game&) = delete;
        Game& operator=(const Game&) = delete;

        // The scope above all others, whose systems work on the whole scene. It has the Time and this Game as services.
        [[nodiscard]] Scope& Engine();

        // A scope for the entity and what is under it, until the entity is destroyed. An entity that has one keeps it, with an
        // error. What a system adds to it while it runs starts with the next stage.
        Scope& AddScope(ConstEntity top);

        // The nearest one at or above the entity
        [[nodiscard]] Scope& ScopeOf(ConstEntity entity);

        // PreUpdate, then the three fixed stages for each step that is due, then Update and PostUpdate. In each stage, the
        // systems of a scope run before those of the scopes under it, and in the order they were added.
        void RunFrame(double seconds);
    private:
        friend class Scope;
        friend class ScopeTree;

        using SystemTrackers = std::vector<std::unique_ptr<ChangeTracker>>; // one for each Changes the system asks for

        bool AddSystem(Scope& scope, const System& system);
        void AddTrackers(const System& system, SystemTrackers& trackers);

        // The one that is on in the scope or above it, the highest if there are more, as it covers the others. Null if none is.
        [[nodiscard]] static SystemRun* RunOf(const Scope& scope, const System& system);

        // Works out what runs in each stage and with what, if anything in the scopes changed, and lets go of the trackers of
        // systems that are on nowhere any more
        void Arrange();

        // Looks up what the system is called with. False if a service is missing, which is logged once.
        bool FillIn(SystemRun& run);

        void Run(Stage stage, const Time& time);

        // From the ScopeTree: the entity is in another scope now, or its own is under another one, with all that is under it
        void OnMoved(entt::entity entity);

        // From the ScopeTree: the scope's top is being destroyed, and nothing is in it any more
        void OnGone(std::unique_ptr<Scope> scope);
    private:
        SceneEntities& m_entities;
        GameTiming m_timing;

        Time m_time; // of the stage that runs
        double m_elapsed = 0.0;   // seconds in all frames so far
        double m_unstepped = 0.0; // seconds that weren't a whole step yet
        uint64_t m_steps = 0;

        std::unique_ptr<ScopeTree> m_scopes;
        std::unordered_map<const System*, SystemTrackers> m_trackers; // of the systems that are on somewhere

        std::array<std::vector<SystemRun*>, kStageCount> m_runs;
        bool m_arranged = false;

        bool m_running = false;
        std::vector<std::unique_ptr<Scope>> m_gone; // in the stage that runs, whose systems may still use their services
    };

    inline void Describe(TypeBuilder<Game>& game) { game.Named("Game"); }
}
