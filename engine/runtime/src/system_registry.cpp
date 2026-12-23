#include "crimson/runtime/system_registry.hpp"

#include <algorithm>

#include "crimson/core/log.hpp"

namespace crimson
{
    void SystemRegistry::Register(const System& system)
    {
        if (Find(system.Name()))
        {
            LOG_ERROR("[Game] There is a system named {} already", system.Name());
            return;
        }

        m_systems.push_back(&system);
    }

    const System* SystemRegistry::Find(std::string_view name) const
    {
        const auto found = std::ranges::find(m_systems, name, &System::Name);
        return found != m_systems.end() ? *found : nullptr;
    }
}
