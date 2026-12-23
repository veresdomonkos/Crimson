#pragma once
#include <string>
#include <string_view>

#include <crimson/scene/entity.hpp>
#include <glm/vec3.hpp>

#include "crimson/editor/project_session.hpp"
#include "crimson/editor/ui/drag_drop.hpp"

namespace crimson::editor
{
    // What the Hierarchy and the Scene view do with entities: duplicate, copy, paste and reorder. They act on the session's
    // selection. What comes from an instance's scene can only be looked at, so none of them touches it.
    namespace entity_commands
    {
        // Whether the commands can run. They only look at the selection, never at the clipboard, as menus ask every frame.
        // An instance root can be copied, as the entities under it are its scene's, but not what is inside one.
        [[nodiscard]] bool CanCopy(const ProjectSession& session);

        // The scene's root can only be copied, as nothing goes next to it and it is always there
        [[nodiscard]] bool CanDuplicate(const ProjectSession& session);
        [[nodiscard]] bool CanDelete(const ProjectSession& session);

        // Whether something can be added (CanAddTo) where Paste puts it for what is selected
        [[nodiscard]] bool CanPaste(const ProjectSession& session);
        [[nodiscard]] bool CanPasteAsChild(const ProjectSession& session);

        // Whether the entity can be put somewhere else: not the root, and not what is inside an instance
        [[nodiscard]] bool CanMove(const Scene& scene, ConstEntity entity);

        // Copies the selected entity and what is under it right after it, and selects the copy
        void Duplicate(ProjectSession& session);

        // The selected entity and what is under it as text for the clipboard, with its place in the world. Empty if it can't be copied.
        [[nodiscard]] std::string Copy(const ProjectSession& session);

        // Makes the entities of the text, if it is any, and selects the first. They go right after the target, under its
        // parent, or last under it as a child. For the root and without a target they go last under the root. They stay where
        // they were in the world.
        void Paste(ProjectSession& session, std::string_view text, ConstEntity target, bool asChild);

        // Puts the entity last under the parent. One that is there already keeps its place among the others.
        void Reparent(ProjectSession& session, ConstEntity moved, ConstEntity parent);

        // Puts the entity where it was dropped on the target's row, which is under the target for into, and beside it for
        // before and after, in the target's parent. After an open row with children is first among them. The entity stays
        // where it is in the world. Returns false, and changes nothing, for what can't be done: an entity that can't be moved,
        // onto itself or what is under it, into an instance, or beside the root.
        bool Reorder(ProjectSession& session, ConstEntity moved, ConstEntity target, ui::drag_drop::RowZone zone, bool targetOpen);

        // Puts an entity that was just made at a position in the world. It keeps its rotation and scale, under its parent's.
        void PutAt(ProjectSession& session, ConstEntity entity, const glm::vec3& position);
    }
}
