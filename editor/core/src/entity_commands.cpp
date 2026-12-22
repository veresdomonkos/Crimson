#include "crimson/editor/entity_commands.hpp"

#include <algorithm>
#include <span>
#include <vector>

#include <crimson/scene/scene_fragment.hpp>

namespace crimson::editor::entity_commands
{
    static void SelectFirst(ProjectSession& session, const std::vector<ConstEntity>& created)
    {
        if (!created.empty())
            session.SelectEntity(created.front());
    }

    // What the entity is under, or an invalid one for a root
    static ConstEntity ParentOf(const Scene& scene, ConstEntity entity)
    {
        return scene.GetEntity(entity.Get<RelationshipComponent>().Parent);
    }

    static bool IsInstanced(ConstEntity entity) { return entity.Has<InstancedComponent>(); }

    bool CanCopy(const ProjectSession& session)
    {
        const ConstEntity selected = session.GetSelected();
        return selected && !IsInstanced(selected);
    }

    bool CanPaste(const ProjectSession& session)
    {
        const ConstEntity selected = session.GetSelected();
        return !selected || !IsInstanced(selected);
    }

    bool CanPasteAsChild(const ProjectSession& session)
    {
        const ConstEntity selected = session.GetSelected();
        return selected && !IsInstanced(selected) && !selected.Has<SceneInstanceComponent>();
    }

    void Duplicate(ProjectSession& session)
    {
        if (!CanCopy(session))
            return;

        const std::vector<ConstEntity> selected{ session.GetSelected() };
        SelectFirst(session, session.GetSceneEditor().Duplicate(selected));
    }

    std::string Copy(const ProjectSession& session)
    {
        if (!CanCopy(session))
            return {};

        const std::vector<ConstEntity> selected{ session.GetSelected() };
        return scene_fragments::Write(session.GetScene(), selected, session.GetAssets());
    }

    void Paste(ProjectSession& session, std::string_view text, ConstEntity target, bool asChild)
    {
        const Scene& scene = session.GetScene();

        ConstEntity parent;
        size_t index = scene.GetRoots().size();

        if (target)
        {
            if (IsInstanced(target) || (asChild && target.Has<SceneInstanceComponent>()))
                return;

            if (asChild)
            {
                parent = target;
                index = target.Get<RelationshipComponent>().Children.size();
            }
            else
            {
                parent = ParentOf(scene, target);
                index = scene.GetSiblingIndex(target) + 1;
            }
        }

        SelectFirst(session, session.GetSceneEditor().Paste(text, parent, index));
    }

    // The children of the parent, or the roots for none
    static std::span<const entt::entity> ChildrenOf(const Scene& scene, ConstEntity parent)
    {
        return parent ? std::span<const entt::entity>(parent.Get<RelationshipComponent>().Children) : scene.GetRoots();
    }

    // The index for the last place under the parent, or where the entity is if it is under it already
    static size_t LastUnder(const Scene& scene, ConstEntity moved, ConstEntity parent)
    {
        return ParentOf(scene, moved).GetRaw() == parent.GetRaw() ? scene.GetSiblingIndex(moved) : ChildrenOf(scene, parent).size();
    }

    void Reparent(ProjectSession& session, ConstEntity moved, ConstEntity parent)
    {
        if (moved && !IsInstanced(moved))
            session.GetSceneEditor().Place(moved, parent, LastUnder(session.GetScene(), moved, parent));
    }

    bool Reorder(ProjectSession& session, ConstEntity moved, ConstEntity target, ui::drag_drop::RowZone zone, bool targetOpen)
    {
        using ui::drag_drop::RowZone;

        if (!moved || !target || moved == target || IsInstanced(moved) || IsInstanced(target))
            return false;

        const bool isInstance = target.Has<SceneInstanceComponent>();
        if (zone == RowZone::Into && isInstance)
            return false;

        const Scene& scene = session.GetScene();
        SceneEditor& editor = session.GetSceneEditor();

        if (zone == RowZone::Into)
            return editor.Place(moved, target, LastUnder(scene, moved, target));

        if (zone == RowZone::After && targetOpen && !isInstance && !ChildrenOf(scene, target).empty())
            return editor.Place(moved, target, 0);

        // Where the target is without the entity, as it is taken out first
        const ConstEntity parent = ParentOf(scene, target);
        const std::span<const entt::entity> children = ChildrenOf(scene, parent);

        std::vector<entt::entity> siblings(children.begin(), children.end());
        std::erase(siblings, moved.GetRaw());

        const size_t at = static_cast<size_t>(std::ranges::find(siblings, target.GetRaw()) - siblings.begin());
        return editor.Place(moved, parent, zone == RowZone::After ? at + 1 : at);
    }
}
