#pragma once
#include <string_view>
#include <vector>

#include "crimson/runtime/system.hpp"

namespace crimson
{
    // The systems there are, by name, for what only has the name of one, as a script does. C++ code names the System itself.
    // They aren't in the TypeRegistry, as a system is a function with a stage and not a type with fields.
    class SystemRegistry
    {
    public:
        // Refused, with an error, if another one has its name
        void Register(const System& system);
        void Register(System&& system) = delete; // only its address is kept

        // Null if there is none
        [[nodiscard]] const System* Find(std::string_view name) const;
    private:
        std::vector<const System*> m_systems;
    };
}
