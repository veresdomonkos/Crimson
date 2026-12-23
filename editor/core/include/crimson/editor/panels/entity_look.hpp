#pragma once
#include <string>

#include <crimson/scene/entity.hpp>
#include <crimson/types/type_registry.hpp>

namespace crimson::editor
{
    // What kind of entity it is, at a glance: the icon of its first component that has one
    [[nodiscard]] const char* EntityIcon(ConstEntity entity, const TypeRegistry& types);

    // The names of everything the entity is under, "Player 1 / Head", and empty for a root. The parent alone wouldn't tell
    // what is in two instances of a scene apart.
    [[nodiscard]] std::string EntityPath(ConstEntity entity);

    // The same as the text beside its name, "in Player 1 / Head"
    [[nodiscard]] std::string EntityLocation(ConstEntity entity);
}
