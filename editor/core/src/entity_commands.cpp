#include "crimson/editor/entity_commands.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include <crimson/core/log.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/project/project.hpp>
#include <crimson/scene/scene_fragment.hpp>
#include <crimson/scene/scene_instances.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "crimson/editor/panels/asset_tiles.hpp"
#include "crimson/editor/panels/entity_look.hpp"
#include "crimson/editor/scene_of_entity.hpp"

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

    bool CanCopy(ConstEntity entity)
    {
        return entity && !entity.Has<InstancedComponent>();
    }

    bool CanMove(const Scene& scene, ConstEntity entity)
    {
        return CanCopy(entity) && entity != scene.GetRoot();
    }

    bool CanPaste(const Scene& scene, ConstEntity target, bool asChild)
    {
        return (target || !asChild) && CanAddTo(PasteParent(scene, target, asChild));
    }

    // The file name of the scene the entity is from, which is that of the nearest instance above it
    static std::string SceneNameOf(const ProjectSession& session, ConstEntity entity)
    {
        const Scene& scene = session.GetScene();

        ConstEntity instance = ParentOf(scene, entity);
        while (instance && !instance.Has<SceneInstanceComponent>())
            instance = ParentOf(scene, instance);

        const AssetInfo* info = instance ? session.GetAssets().Database().GetInfo(instance.Get<SceneInstanceComponent>().Scene) : nullptr;
        return info ? AssetFileName(info->Path) : "a placed scene";
    }

    // Why no scene can be made of the entity, empty if one can
    static std::string WhyNotAScene(const ProjectSession& session, ConstEntity entity)
    {
        const std::string name = EntityName(session, entity);

        if (entity.Has<InstancedComponent>())
            return name + " is part of " + SceneNameOf(session, entity) + ", so it can't be made into a scene here";

        if (entity.Has<SceneInstanceComponent>())
            return name + " is a placed scene already. Unpack it first to make a scene from it";

        if (entity == session.GetScene().GetRoot())
            return "The root of the open scene can't be made into a scene";

        if (const std::string problem = Project::ValidateName(name); !problem.empty())
            return name + " can't be a file's name: " + problem;

        return {};
    }

    static void WarnAboutLeftOut(const ProjectSession& session, const EntityScene& made, std::string_view path)
    {
        const Scene& scene = session.GetScene();

        for (const OutsideReference& left : made.LeftOut)
        {
            LOG_WARN("[Scene] {} of {}'s {} named {}, which isn't in {}, so it is empty there", left.Field, EntityName(session, scene.FindEntity(left.Entity)),
                left.Component, EntityName(session, scene.FindEntity(left.Named)), AssetFileName(std::string(path)));
        }
    }

    SceneID MakeScene(ProjectSession& session, ConstEntity entity, std::string_view folder)
    {
        if (!entity)
            return {};

        if (const std::string problem = WhyNotAScene(session, entity); !problem.empty())
        {
            LOG_ERROR("[Scene] {}", problem);
            return {};
        }

        const EntityScene made = SceneOfEntity(session.GetScene(), entity, session.GetTypes());
        const std::string path = asset_tiles::FreePath(session.GetAssets().Database(), folder, EntityName(session, entity),
            asset_tiles::NewFileExtension(session.GetTypes(), &TypeOf<SceneAsset>()));

        const SceneID created = session.GetAssetEditor().Create(path, made.Content);

        // A file that was written but not imported has an id too
        if (!created || !session.GetAssets().Find(created) || !session.GetSceneEditor().MakeInstance(entity, created))
            return {};

        // Only once the scene was made. The entities it names are still found by their ids.
        WarnAboutLeftOut(session, made, path);
        return created;
    }

    bool CanUnpack(const ProjectSession& session, ConstEntity entity)
    {
        if (!CanCopy(entity) || !entity.Has<SceneInstanceComponent>())
            return false;

        const SceneID source = entity.Get<SceneInstanceComponent>().Scene;
        return session.GetAssets().Find(source) && !SceneUses(source, session.GetSceneAsset(), session.GetAssets());
    }

    void Unpack(ProjectSession& session, ConstEntity entity)
    {
        session.GetSceneEditor().Unpack(entity);
    }

    void Duplicate(ProjectSession& session, ConstEntity entity)
    {
        if (CanMove(session.GetScene(), entity))
            SelectFirst(session, session.GetSceneEditor().Duplicate({ &entity, 1 }));
    }

    std::string Copy(const ProjectSession& session, ConstEntity entity)
    {
        return CanCopy(entity) ? scene_fragments::Write({ &entity, 1 }, session.GetAssets()) : std::string();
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
