#include "crimson/runtime/game.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <utility>

#include "crimson/core/log.hpp"
#include "scope_tree.hpp"

namespace crimson
{
    Game::Game(Scene& scene, GameTiming timing)
        : m_entities(scene.Entities()), m_timing(timing),
          m_scopes(std::make_unique<ScopeTree>(*this, m_entities))
    {
        Engine().LendService(m_time);
        Engine().LendService(*this);
    }

    Game::~Game() = default;

    Scope& Game::Engine()
    {
        return m_scopes->Engine();
    }

    const Scope& Game::Engine() const
    {
        return m_scopes->Engine();
    }

    Scope& Game::AddScope(ConstEntity top)
    {
        Scope& scope = ScopeOf(top);
        if (scope.m_top == top.GetRaw())
        {
            LOG_ERROR("[Game] An entity has a scope already, so it doesn't get another");
            return scope;
        }

        return m_scopes->Add(top.GetRaw());
    }

    Scope& Game::ScopeOf(ConstEntity entity)
    {
        assert(entity && entity.GetEntities() == &m_entities && "Only what is in the game's scene is in a scope");
        return m_scopes->ScopeOf(entity.GetRaw());
    }

    bool Game::AddSystem(Scope& scope, const System& system)
    {
        if (scope.FindRun(system))
            return true;

        auto made = std::make_unique<SystemRun>(system, scope, m_entities, ScenePart(m_entities, *m_scopes, scope));
        SystemRun& run = *made;
        if (!HasServices(run))
            return false;

        // From here on, the changes of what is in the scope are this run's, unless one above covers it
        scope.m_systems.push_back(std::move(made));

        std::shared_ptr<SystemTrackers>& trackers = m_trackers[&system];
        if (trackers)
        {
            for (const std::unique_ptr<ChangeTracker>& tracker : *trackers)
                tracker->FindReaders(scope.m_top);
        }
        else
        {
            trackers = std::make_shared<SystemTrackers>();
            for (const auto& [component, make] : system.m_makeTrackers)
                trackers->push_back(make(m_entities, *m_scopes, system));
        }

        run.Trackers = trackers;
        return true;
    }

    bool Game::HasServices(SystemRun& run)
    {
        bool hasAll = true;
        for (const System::ServiceType service : run.What.m_services)
        {
            const TypeInfo& type = service();
            if (run.In.FindService(type))
                continue;

            if (!run.Waits)
                LOG_ERROR("[Game] {} can't run: it needs {}, which neither its scope nor one above has", run.What.Name(), type.Name);
            hasAll = false;
        }

        run.Waits = !hasAll;
        if (hasAll)
        {
            // Its sources can be others than last time, as a scope can be moved
            for (const auto subscribe : run.What.m_subscribers)
                subscribe(run);
        }

        return hasAll;
    }

    void Game::RunFrame(double seconds)
    {
        const double frame = std::min(seconds, m_timing.LongestFrame);
        const double unstepped = m_unstepped + frame;
        m_unstepped = std::fmod(unstepped, m_timing.Step);

        const auto steps = std::lround((unstepped - m_unstepped) / m_timing.Step);
        const auto fraction = static_cast<float>(m_unstepped / m_timing.Step);

        const Time frameTime{ static_cast<float>(frame), m_elapsed, fraction };
        m_elapsed += frame;

        Run(Stage::PreUpdate, frameTime);

        for (long step = 0; step < steps; ++step)
        {
            const Time stepTime{ static_cast<float>(m_timing.Step), static_cast<double>(m_steps) * m_timing.Step, fraction };
            ++m_steps;

            Run(Stage::PreFixed, stepTime);
            Run(Stage::Fixed, stepTime);
            Run(Stage::PostFixed, stepTime);
        }

        Run(Stage::Update, frameTime);
        Run(Stage::PostUpdate, frameTime);
    }

    void Game::Run(Stage stage, const Time& time)
    {
        assert(!m_running && "A system can't run a frame");

        // The trackers no run has any more. Not when a scope goes, as the next level often has the same systems on, and new
        // trackers would go through the whole scene.
        std::erase_if(m_trackers, [](const auto& shared) { return shared.second.use_count() == 1; });

        // All of them first, as what a system turns on starts with the next stage
        std::vector<SystemRun*> runs;
        AddRunsOf(Engine(), stage, runs);

        m_time = time;
        m_running = true;

        for (SystemRun* run : runs)
        {
            // One before it can have destroyed its scope, or moved it away from a service
            if (!m_entities.Valid(run->In.m_top) || !HasServices(*run))
                continue;

            for (const std::unique_ptr<ChangeTracker>& tracker : *run->Trackers)
                tracker->Update(*run);
            for (const auto& [event, inbox] : run->Inboxes)
                inbox->TakeNew();

            run->What.m_call(*run);
        }

        m_running = false;

        // In the order they went, which is the deepest first
        for (std::unique_ptr<Scope>& scope : m_gone)
            scope.reset();
        m_gone.clear();
    }

    void Game::AddRunsOf(const Scope& scope, Stage stage, std::vector<SystemRun*>& runs)
    {
        for (const std::unique_ptr<SystemRun>& run : scope.m_systems)
        {
            if (run->What.When() == stage && scope.HighestRun(run->What) == run.get())
                runs.push_back(run.get());
        }

        for (const std::unique_ptr<Scope>& below : scope.m_below)
            AddRunsOf(*below, stage, runs);
    }

    void Game::OnMoved(entt::entity entity)
    {
        for (const auto& [system, trackers] : m_trackers)
        {
            for (const std::unique_ptr<ChangeTracker>& tracker : *trackers)
                tracker->FindReaders(entity);
        }
    }

    void Game::OnGone(std::unique_ptr<Scope> scope)
    {
        if (m_running)
            m_gone.push_back(std::move(scope));
    }
}
