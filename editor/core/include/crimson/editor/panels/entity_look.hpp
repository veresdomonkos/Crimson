#pragma once
#include <string>

#include <crimson/scene/entity.hpp>

#include "crimson/editor/panels/kind_look.hpp"

namespace crimson::editor
{
    class ProjectSession;

    // The look of the entity's kind, with the icon of its own light type for a light. The top (GetTop) is the open scene,
    // also in a running game, which has a root of its own over it.
    [[nodiscard]] KindLook EntityLook(const ProjectSession& session, ConstEntity entity);

    // What an entity of the open scene is called while it has no name: the top (GetTop) is called what the scene's file is.
    // Anything else, like what a runtime spawned, is "Unnamed", and so is the top of a scene without a file. It is never
    // saved, so an entity that is given this as its name in the editor has none.
    [[nodiscard]] std::string NameWhenNone(const ProjectSession& session, ConstEntity entity);

    // What the editor calls an entity of the open scene: its name, or else NameWhenNone
    [[nodiscard]] std::string EntityName(const ProjectSession& session, ConstEntity entity);

    // The names of everything the entity is under, "Player 1 / Head", without the top, as everything is under that. The
    // parent alone wouldn't tell what is in two instances of a scene apart.
    [[nodiscard]] std::string EntityPath(const ProjectSession& session, ConstEntity entity);

    // The same as the text beside its name, "in Player 1 / Head"
    [[nodiscard]] std::string EntityLocation(const ProjectSession& session, ConstEntity entity);
}
