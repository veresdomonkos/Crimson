#include "crimson/editor/entity_commands.hpp"

#include <algorithm>
#include <vector>

#include <crimson/scene/component_types.hpp>
#include <crimson/scene/scene_fragment.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace crimson::editor::entity_commands
{
    static void SelectFirst(ProjectSession& session, const std::vector<ConstEntity>& created)
    {
        if (!created.empty())
            session.SelectEntity(created.front());
    }

    // What the entity is under, or an invalid one for the root
    static ConstEntity ParentOf(const Scene& scene, ConstEntity entity)
    {
        return scene.GetEntity(entity.Get<RelationshipComponent>().Parent);
    }

    static size_t ChildCount(ConstEntity entity) { return entity.Get<RelationshipComponent>().Children.size(); }

    // What a paste for the target goes under, which is the target itself as a child. Nothing goes beside the root.
    static ConstEntity PasteParent(const Scene& scene, ConstEntity target, bool asChild)
    {
        if (!target || target == scene.GetRoot())
            return scene.GetRoot();

        return asChild ? target : ParentOf(scene, target);
    }

    bool CanCopy(const ProjectSession& session)
    {
        const ConstEntity selected = session.GetSelected();
        return selected && !selected.Has<InstancedComponent>();
    }

    bool CanDuplicate(const ProjectSession& session)
    {
        return CanMove(session.GetScene(), session.GetSelected());
    }

    bool CanDelete(const ProjectSession& session)
    {
        return CanMove(session.GetScene(), session.GetSelected());
    }

    bool CanPaste(const ProjectSession& session)
    {
        return CanAddTo(PasteParent(session.GetScene(), session.GetSelected(), false));
    }

    bool CanPasteAsChild(const ProjectSession& session)
    {
        const ConstEntity selected = session.GetSelected();
        return selected && CanAddTo(selected);
    }

    bool CanMove(const Scene& scene, ConstEntity entity)
    {
        return entity && entity != scene.GetRoot() && !entity.Has<InstancedComponent>();
    }

    void Duplicate(ProjectSession& session)
    {
        if (!CanDuplicate(session))
            return;

        const std::vector<ConstEntity> selected{ session.GetSelected() };
        SelectFirst(session, session.GetSceneEditor().Duplicate(selected));
    }

    std::string Copy(const ProjectSession& session)
    {
        if (!CanCopy(session))
            return {};

        const std::vector<ConstEntity> selected{ session.GetSelected() };
        return scene_fragments::Write(selected, session.GetAssets());
    }

    void Paste(ProjectSession& session, std::string_view text, ConstEntity target, bool asChild)
    {
        const Scene& scene = session.GetScene();
        const ConstEntity parent = PasteParent(scene, target, asChild);

        const bool isLast = !target || parent == target;
        const size_t index = isLast ? ChildCount(parent) : scene.GetSiblingIndex(target) + 1;

        SelectFirst(session, session.GetSceneEditor().Paste(text, parent, index));
    }

    // The index for the last place under the parent, or where the entity is if it is under it already
    static size_t LastUnder(const Scene& scene, ConstEntity moved, ConstEntity parent)
    {
        return ParentOf(scene, moved) == parent ? scene.GetSiblingIndex(moved) : ChildCount(parent);
    }

    void Reparent(ProjectSession& session, ConstEntity moved, ConstEntity parent)
    {
        const Scene& scene = session.GetScene();

        if (parent && CanMove(scene, moved))
            session.GetSceneEditor().Place(moved, parent, LastUnder(scene, moved, parent));
    }

    bool Reorder(ProjectSession& session, ConstEntity moved, ConstEntity target, ui::drag_drop::RowZone zone, bool targetOpen)
    {
        using ui::drag_drop::RowZone;

        const Scene& scene = session.GetScene();
        SceneEditor& editor = session.GetSceneEditor();

        if (!target || moved == target || !CanMove(scene, moved))
            return false;

        if (zone == RowZone::Into)
            return editor.Place(moved, target, LastUnder(scene, moved, target));

        if (target == scene.GetRoot())
            return false;

        if (zone == RowZone::After && targetOpen && CanAddTo(target) && ChildCount(target) > 0)
            return editor.Place(moved, target, 0);

        // Where the target is without the entity, as it is taken out first
        const ConstEntity parent = ParentOf(scene, target);

        std::vector<entt::entity> siblings = parent.Get<RelationshipComponent>().Children;
        std::erase(siblings, moved.GetRaw());

        const size_t at = static_cast<size_t>(std::ranges::find(siblings, target.GetRaw()) - siblings.begin());
        return editor.Place(moved, parent, zone == RowZone::After ? at + 1 : at);
    }

    void PutAt(ProjectSession& session, ConstEntity entity, const glm::vec3& position)
    {
        const TransformComponent local = session.GetScene().ToLocal(entity, glm::translate(glm::mat4(1.0f), position));
        session.GetSceneEditor().Edit<TransformComponent>(entity, [&](TransformComponent& transform) { transform.Position = local.Position; });
    }
}
