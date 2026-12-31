#pragma once
#include <string>

#include "crimson/scene/components.hpp"
#include "crimson/scene/entity.hpp"

namespace crimson
{
    // For the log. What a game made often has no name.
    [[nodiscard]] inline std::string NameOf(ConstEntity entity)
    {
        const auto* name = entity.TryGet<NameComponent>();
        return name && !name->Name.empty() ? "'" + name->Name + "'" : "the entity " + entity.Get<IdComponent>().Id.ToString();
    }
}
