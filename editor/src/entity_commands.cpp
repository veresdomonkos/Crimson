#include "crimson_editor/entity_commands.hpp"

#include <algorithm>
#include <span>
#include <vector>

#include <crimson/scene/scene_fragment.hpp>

namespace crimson::editor::entity_commands
{
    // The entities of the scene, which the edit history only sees if each is recorded. The ones from an instance aren't
    // as they are its scene's, and come back by themselves when it is expanded.
    static void RecordCreatedTree(SceneEdits& edits, Scene& scene, Entity entity)
    {
        if (entity.HasComponent<InstancedComponent>())
            return;

        edits.RecordCreated(entity);

        const std::vector<entt::entity> children = entity.GetComponent<RelationshipComponent>().Children;

        for (const entt::entity child : children)
            RecordCreatedTree(edits, scene, scene.GetEntity(child));
    }

    static void Adopt(ProjectSession& session, std::span<const Entity> created)
    {
        if (created.empty())
            return;

        for (const Entity entity : created)
            RecordCreatedTree(session.GetSceneEdits(), session.GetScene(), entity);

        session.SelectEntity(created.front());
        session.MarkEdited();
    }

    static bool IsInstanced(Entity entity) { return entity.HasComponent<InstancedComponent>(); }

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
        return selected && !IsInstanced(selected) && !selected.HasComponent<SceneInstanceComponent>();
    }

    void Duplicate(ProjectSession& session)
    {
        if (!CanCopy(session))
            return;

        const std::vector<Entity> selected{ session.GetSelected() };
        Adopt(session, scene_fragments::Duplicate(session.GetScene(), selected, session.GetAssets(), session.GetSceneAsset()));
    }

    std::string Copy(ProjectSession& session)
    {
        if (!CanCopy(session))
            return {};

        const std::vector<Entity> selected{ session.GetSelected() };
        return scene_fragments::Write(session.GetScene(), selected, session.GetAssets());
    }

    void Paste(ProjectSession& session, std::string_view text, Entity target, bool asChild)
    {
        Scene& scene = session.GetScene();

        Entity parent;
        size_t index = scene.GetRoots().size();

        if (target)
        {
            if (IsInstanced(target) || (asChild && target.HasComponent<SceneInstanceComponent>()))
                return;

            const entt::entity above = target.GetComponent<RelationshipComponent>().Parent;

            if (asChild)
            {
                parent = target;
                index = target.GetComponent<RelationshipComponent>().Children.size();
            }
            else
            {
                parent = above == entt::null ? Entity{} : scene.GetEntity(above);
                index = scene.GetSiblingIndex(target) + 1;
            }
        }

        Adopt(session, scene_fragments::Paste(text, scene, parent, index, session.GetAssets(), session.GetSceneAsset()));
    }

    bool Reorder(ProjectSession& session, Entity moved, Entity target, ui::drag_drop::RowZone zone, bool targetOpen)
    {
        using ui::drag_drop::RowZone;

        if (!moved || !target || moved == target || IsInstanced(moved) || IsInstanced(target))
            return false;

        const bool isInstance = target.HasComponent<SceneInstanceComponent>();
        if (zone == RowZone::Into && isInstance)
            return false;

        Scene& scene = session.GetScene();
        SceneEdits& edits = session.GetSceneEdits();
        edits.Record(moved);

        bool done = false;

        if (zone == RowZone::Into)
        {
            done = scene.SetParent(moved, target);
        }
        else if (zone == RowZone::After && targetOpen && !isInstance && !target.GetComponent<RelationshipComponent>().Children.empty())
        {
            done = scene.Move(moved, target, 0);
        }
        else
        {
            const entt::entity above = target.GetComponent<RelationshipComponent>().Parent;
            const Entity parent = above == entt::null ? Entity{} : scene.GetEntity(above);

            // Where the target is without the entity, as it is taken out first
            std::vector<entt::entity> siblings = parent ? parent.GetComponent<RelationshipComponent>().Children : std::vector<entt::entity>(scene.GetRoots().begin(), scene.GetRoots().end());
            std::erase(siblings, moved.GetHandle());

            const size_t at = static_cast<size_t>(std::ranges::find(siblings, target.GetHandle()) - siblings.begin());
            done = scene.Move(moved, parent, zone == RowZone::After ? at + 1 : at);
        }

        if (done)
            session.MarkEdited();

        return done;
    }
}
