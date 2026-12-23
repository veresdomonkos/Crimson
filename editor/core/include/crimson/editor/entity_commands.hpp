#pragma once
#include <string>
#include <string_view>

#include <crimson/scene/entity.hpp>
#include <glm/vec3.hpp>

#include "crimson/editor/project_session.hpp"
#include "crimson/editor/ui/drag_drop.hpp"

namespace crimson::editor
{
    // What the Hierarchy and the Scene view do with entities: duplicate, copy, paste and reorder. What comes from an
    // instance's scene can only be looked at, so none of them touches it.
    namespace entity_commands
    {
        // Whether the commands can run for an entity, which an invalid one never can. They never look at the clipboard, as
        // menus ask every frame.

        // Copied or renamed: an instance too, as the entities under it are its scene's, but not what is inside one
        [[nodiscard]] bool CanCopy(ConstEntity entity);

        // Moved, duplicated or deleted: not the scene's root, as nothing goes next to it and it is always there, and not what
        // is inside an instance
        [[nodiscard]] bool CanMove(const Scene& scene, ConstEntity entity);

        // Whether something can be added (CanAddTo) where Paste puts it, for which there has to be a target only as a child
        [[nodiscard]] bool CanPaste(const Scene& scene, ConstEntity target, bool asChild);

        // Copies the entity and what is under it right after it, and selects the copy
        void Duplicate(ProjectSession& session, ConstEntity entity);

        // The entity and what is under it as text for the clipboard, with its place in the world. Empty if it can't be copied.
        [[nodiscard]] std::string Copy(const ProjectSession& session, ConstEntity entity);

        // Makes the entities of the text, if it is any, and selects the first. They go right after the target, under its
        // parent, or last under it as a child. For the root and without a target they go last under the root. They stay where
        // they were in the world.
        void Paste(ProjectSession& session, std::string_view text, ConstEntity target, bool asChild);

        // Puts the entity where it was dropped on the target's row, which is under the target for into, last unless it is
        // there already, and beside it for before and after, in the target's parent. After an open row with children is
        // first among them, unless nothing can be added to it. The entity stays where it is in the world. Returns false,
        // and changes nothing, for what can't be done: an entity that can't be moved, onto itself or what is under it,
        // into an instance, or beside the root.
        bool Reorder(ProjectSession& session, ConstEntity moved, ConstEntity target, ui::drag_drop::RowZone zone, bool targetOpen);

        // Writes the entity and what is under it to a new scene file in the folder, named after it, and makes it an instance of
        // that scene. The new scene is returned, or an empty id for what is refused or fails, which is logged and leaves the
        // open scene as it was. A reference to something outside is empty in the new file, which is warned about.
        SceneID MakeScene(ProjectSession& session, ConstEntity entity, std::string_view folder);

        // An instance whose scene can be used. It loads nothing, as menus ask every frame.
        [[nodiscard]] bool CanUnpack(const ProjectSession& session, ConstEntity entity);

        // Makes what the instance's scene has the open scene's own
        void Unpack(ProjectSession& session, ConstEntity entity);

        // Puts an entity that was just made at a position in the world. It keeps its rotation and scale, under its parent's.
        void PutAt(ProjectSession& session, ConstEntity entity, const glm::vec3& position);
    }
}
