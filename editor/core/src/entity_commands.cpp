#include "crimson/editor/entity_commands.hpp"

#include <algorithm>
#include <span>
#include <vector>

#include <crimson/scene/scene_fragment.hpp>

namespace crimson::editor::entity_commands
{
    // The scene tells the history of the entities it made
    static void Adopt(ProjectSession& session, std::span<const Entity> created, const char* label)
    {
        if (created.empty())
            return;

        session.SelectEntity(created.front());
        session.GetHistory().Label(label);
        session.MarkEdited();
    }

    static bool IsInstanced(Entity entity) { return entity.Has<InstancedComponent>(); }

    bool CanCopy(const ProjectSession& session)
    {
        const Entity selected = session.GetSelected();
        return selected && !IsInstanced(selected);
    }

    bool CanPaste(const ProjectSession& session)
    {
        const Entity selected = session.GetSelected();
        return !selected || !IsInstanced(selected);
    }

    bool CanPasteAsChild(const ProjectSession& session)
    {
        const Entity selected = session.GetSelected();
        return selected && !IsInstanced(selected) && !selected.Has<SceneInstanceComponent>();
    }

    void Duplicate(ProjectSession& session)
    {
        if (!CanCopy(session))
            return;

        const std::vector<ConstEntity> selected{ session.GetSelected() };
        Adopt(session, scene_fragments::Duplicate(session.GetScene(), selected, session.GetAssets(), session.GetSceneAsset()), "Duplicate");
    }

    std::string Copy(ProjectSession& session)
    {
        if (!CanCopy(session))
            return {};

        const std::vector<ConstEntity> selected{ session.GetSelected() };
        return scene_fragments::Write(session.GetScene(), selected, session.GetAssets());
    }

    void Paste(ProjectSession& session, std::string_view text, Entity target, bool asChild)
    {
        Scene& scene = session.GetScene();

        Entity parent;
        size_t index = scene.GetRoots().size();

        if (target)
        {
            if (IsInstanced(target) || (asChild && target.Has<SceneInstanceComponent>()))
                return;

            const entt::entity above = target.Get<RelationshipComponent>().Parent;

            if (asChild)
            {
                parent = target;
                index = target.Get<RelationshipComponent>().Children.size();
            }
            else
            {
                parent = above == entt::null ? Entity{} : scene.GetEntity(above);
                index = scene.GetSiblingIndex(target) + 1;
            }
        }

        Adopt(session, scene_fragments::Paste(text, scene, parent, index, session.GetAssets(), session.GetSceneAsset()), "Paste");
    }

    bool Reorder(ProjectSession& session, Entity moved, Entity target, ui::drag_drop::RowZone zone, bool targetOpen)
    {
        using ui::drag_drop::RowZone;

        if (!moved || !target || moved == target || IsInstanced(moved) || IsInstanced(target))
            return false;

        const bool isInstance = target.Has<SceneInstanceComponent>();
        if (zone == RowZone::Into && isInstance)
            return false;

        Scene& scene = session.GetScene();

        bool done = false;

        if (zone == RowZone::Into)
        {
            done = scene.SetParent(moved, target);
        }
        else if (zone == RowZone::After && targetOpen && !isInstance && !target.Get<RelationshipComponent>().Children.empty())
        {
            done = scene.Move(moved, target, 0);
        }
        else
        {
            const entt::entity above = target.Get<RelationshipComponent>().Parent;
            const Entity parent = above == entt::null ? Entity{} : scene.GetEntity(above);

            // Where the target is without the entity, as it is taken out first
            std::vector<entt::entity> siblings = parent ? parent.Get<RelationshipComponent>().Children : std::vector<entt::entity>(scene.GetRoots().begin(), scene.GetRoots().end());
            std::erase(siblings, moved.GetRaw());

            const size_t at = static_cast<size_t>(std::ranges::find(siblings, target.GetRaw()) - siblings.begin());
            done = scene.Move(moved, parent, zone == RowZone::After ? at + 1 : at);
        }

        if (done)
        {
            session.GetHistory().Label(zone == RowZone::Into ? "Reparent" : "Reorder");
            session.MarkEdited();
        }

        return done;
    }
}
