#include "crimson/runtime/game.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <utility>
#include <variant>

#include "crimson/core/log.hpp"
#include "crimson/scene/components.hpp"
#include "scope_tree.hpp"
#include "system_run.hpp"

namespace crimson
{
    Game::Game(Scene& scene, GameTiming timing)
        : m_entities(scene.Entities()), m_timing(timing),
          m_scopes(std::make_unique<ScopeTree>(*this, m_entities,
              [this](entt::entity entity) { OnMoved(entity); },
              [this](std::unique_ptr<Scope> scope) { OnGone(std::move(scope)); }))
    {
        Engine().LendService(m_time);
        Engine().LendService(*this);
    }

    Game::~Game() = default;

    Scope& Game::Engine()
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

        m_arranged = false;
        return m_scopes->Add(top.GetRaw());
    }

    Scope& Game::ScopeOf(ConstEntity entity)
    {
        assert(entity && entity.GetEntities() == &m_entities && "Only what is in the game's scene is in a scope");
        return m_scopes->ScopeOf(entity.GetRaw());
    }

    bool Game::AddSystem(Scope& scope, const System& system)
    {
        if (std::ranges::any_of(scope.m_systems, [&](const auto& run) { return &run->What == &system; }))
            return true;

        SystemTrackers& trackers = m_trackers[&system];
        auto run = std::make_unique<SystemRun>(system, scope, ScenePart(m_entities, *m_scopes, scope), trackers);

        for (const SystemInput& input : system.Inputs())
        {
            if (const auto* tracked = std::get_if<TrackedType>(&input))
                run->Changes.push_back(tracked->MakeChanges(m_entities));
        }

        if (!FillIn(*run))
            return false;

        const bool tracks = !run->Changes.empty();
        scope.m_systems.push_back(std::move(run));
        m_arranged = false;

        // From here on, the changes of what is in the scope are this run's, unless one above covers it
        if (tracks && trackers.empty())
            AddTrackers(system, trackers);
        else if (tracks)
            FindReaders(scope.m_top);

        return true;
    }

    void Game::AddTrackers(const System& system, SystemTrackers& trackers)
    {
        for (const SystemInput& input : system.Inputs())
        {
            const auto* tracked = std::get_if<TrackedType>(&input);
            if (!tracked)
                continue;

            trackers.push_back(std::make_unique<ChangeTracker>(m_entities, *tracked, [this, &system, index = trackers.size()](entt::entity entity) -> ComponentChanges*
            {
                const SystemRun* run = RunOf(m_scopes->ScopeOf(entity), system);
                return run ? run->Changes[index].get() : nullptr;
            }));
        }
    }

    SystemRun* Game::RunOf(const Scope& scope, const System& system)
    {
        SystemRun* highest = nullptr;

        for (const Scope* at = &scope; at; at = at->m_above)
        {
            for (const std::unique_ptr<SystemRun>& run : at->m_systems)
            {
                if (&run->What == &system)
                    highest = run.get();
            }
        }

        return highest;
    }

    void Game::Arrange()
    {
        if (m_arranged)
            return;

        for (std::vector<SystemRun*>& runs : m_runs)
            runs.clear();

        for (const Scope* scope : m_scopes->InOrder())
        {
            for (const std::unique_ptr<SystemRun>& run : scope->m_systems)
            {
                if (RunOf(*scope, run->What) == run.get() && FillIn(*run))
                    m_runs[static_cast<size_t>(run->What.When())].push_back(run.get());
            }
        }

        m_arranged = true;
    }

    bool Game::FillIn(SystemRun& run)
    {
        run.Arguments.clear();

        auto changes = run.Changes.begin();
        bool hasServices = true;

        for (const SystemInput& input : run.What.Inputs())
        {
            if (const auto* service = std::get_if<ServiceInput>(&input))
            {
                const TypeInfo& type = service->Type();
                void* found = run.In.FindService(type);

                if (!found && run.HasServices)
                    LOG_ERROR("[Game] {} can't run: it needs {}, which neither its scope nor one above has", run.What.Name(), type.Name);

                hasServices = hasServices && found;
                run.Arguments.push_back(found);
            }
            else if (std::holds_alternative<TrackedType>(input))
            {
                run.Arguments.push_back((changes++)->get());
            }
            else
            {
                run.Arguments.push_back(&run.Part);
            }
        }

        run.HasServices = hasServices;
        return hasServices;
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

        Arrange();
        m_time = time;
        m_running = true;

        for (const SystemRun* run : m_runs[static_cast<size_t>(stage)])
        {
            // One before it can have destroyed its scope
            if (!m_entities.Valid(run->In.m_top))
                continue;

            for (size_t i = 0; i < run->Changes.size(); ++i)
                run->Trackers[i]->Take(*run->Changes[i]);

            run->What.Call(run->Arguments);
        }

        m_running = false;

        // In the order they went, which is the deepest first
        for (std::unique_ptr<Scope>& scope : m_gone)
            scope.reset();
        m_gone.clear();
    }

    void Game::FindReaders(entt::entity entity)
    {
        for (const auto& [system, trackers] : m_trackers)
        {
            for (const std::unique_ptr<ChangeTracker>& tracker : trackers)
                tracker->OnMoved(entity);
        }

        for (const entt::entity child : m_entities.Get<RelationshipComponent>(entity).Children)
            FindReaders(child);
    }

    void Game::OnMoved(entt::entity entity)
    {
        FindReaders(entity);
        m_arranged = false; // a scope can be under another one now, where other services are found
    }

    void Game::OnGone(std::unique_ptr<Scope> scope)
    {
        m_arranged = false;

        if (m_running)
            m_gone.push_back(std::move(scope));
    }
}
