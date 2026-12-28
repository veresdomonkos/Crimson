#include "crimson/runtime/scope.hpp"

#include <algorithm>
#include <cassert>
#include <utility>

#include "crimson/core/log.hpp"
#include "crimson/runtime/game.hpp"
#include "crimson/runtime/system_run.hpp"

namespace crimson
{
    Scope::Scope(Game& game, Scope* above, entt::entity top)
        : m_game(game), m_above(above), m_top(top)
    {
    }

    Scope::~Scope()
    {
        m_below.clear();
        m_systems.clear();

        while (!m_services.empty())
            m_services.pop_back();
    }

    void Scope::AddService(const TypeInfo& type, std::shared_ptr<void> service)
    {
        assert(service && "A service is an object");

        if (Refuses(type))
            return;

        m_services.push_back({ &type, std::move(service) });
    }

    bool Scope::Refuses(const TypeInfo& type) const
    {
        if (!std::ranges::contains(m_services, &type, &Service::Type))
            return false;

        LOG_ERROR("[Game] A scope has a {} already, so it doesn't get another", type.Name);
        return true;
    }

    void* Scope::FindService(const TypeInfo& type) const
    {
        for (const Scope* scope = this; scope; scope = scope->m_above)
        {
            if (const auto found = std::ranges::find(scope->m_services, &type, &Service::Type); found != scope->m_services.end())
                return found->Object.get();
        }

        return nullptr;
    }

    bool Scope::AddSystem(const System& system)
    {
        return m_game.AddSystem(*this, system);
    }

    SystemRun* Scope::FindRun(const System& system) const
    {
        const auto run = std::ranges::find(m_systems, &system, [](const std::unique_ptr<SystemRun>& on) { return &on->What; });
        return run != m_systems.end() ? run->get() : nullptr;
    }

    bool SystemRun::IsCovered() const
    {
        return In.HighestRun(What) != this;
    }

    bool SystemRun::IsOfWholeScene() const
    {
        return !In.m_above;
    }

    bool EventInbox::Hear(const SystemRun& run, std::span<const ConstEntity> about)
    {
        if (run.IsOfWholeScene())
            return true;

        bool isHeard = false;
        for (const ConstEntity entity : about)
        {
            if (run.Part.Contains(entity))
            {
                m_known.emplace(entity.GetRaw(), entity);
                isHeard = true;
            }
            else if (entity)
                m_known.erase(entity.GetRaw()); // it left the part
            else
                isHeard |= m_known.contains(entity.GetRaw());
        }

        return isHeard;
    }

    void EventInbox::ForgetDestroyed()
    {
        std::erase_if(m_known, [](const auto& known) { return !known.second; });
    }

    SystemRun* Scope::HighestRun(const System& system) const
    {
        SystemRun* highest = nullptr;

        for (const Scope* at = this; at; at = at->m_above)
        {
            if (SystemRun* run = at->FindRun(system))
                highest = run;
        }

        return highest;
    }
}
