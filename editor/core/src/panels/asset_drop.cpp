#include "crimson/editor/panels/asset_drop.hpp"

#include <algorithm>
#include <filesystem>

#include <crimson/scene/component_types.hpp>
#include <crimson/scene/scene_instances.hpp>

#include "crimson/editor/component_edits.hpp"
#include "crimson/editor/entity_commands.hpp"
#include "crimson/editor/inspector/type_plugin.hpp"
#include "crimson/editor/project_session.hpp"

namespace crimson::editor::asset_drop
{
    bool Takes(const EditorContext& context, const TypeInfo& type)
    {
        if (MakesEntity(context, type))
            return true;

        return std::ranges::any_of(Components(context.Session.GetTypes()),
            [&type](const TypeInfo& component) { return FindDropField(component, type) != nullptr; });
    }

    bool MakesEntity(const EditorContext& context, const TypeInfo& type)
    {
        const TypeRegistry& types = context.Session.GetTypes();
        return context.Plugins.MakesFromDrop(type, types) || FindSpawnField(types, type);
    }

    bool CanMake(const EditorContext& context, const AssetInfo& asset)
    {
        if (asset.Type != &TypeOf<SceneAsset>())
            return true;

        const SceneID open = context.Session.GetSceneEditor().GetDocument();
        return !open || !SceneUses(context.Session.GetAssets().Database().As<SceneAsset>(asset.Id), open, context.Session.GetAssets());
    }

    ConstEntity Make(EditorContext& context, AssetID asset, ConstEntity parent)
    {
        const AssetInfo* info = context.Session.GetAssets().Database().GetInfo(asset);
        if (!info)
            return {};

        if (context.Plugins.MakesFromDrop(*info->Type, context.Session.GetTypes()))
            return context.Plugins.MakeFromDrop(*info, context, parent);

        const FieldInfo* spawn = FindSpawnField(context.Session.GetTypes(), *info->Type);
        if (!spawn)
            return {};

        SceneEditor& editor = context.Session.GetSceneEditor();

        const ConstEntity entity = editor.Create(std::filesystem::path(info->Path).stem().string(), parent);
        if (!entity)
            return {};

        editor.Put(entity, AnyValue::New(*spawn->Owner));
        AssignAsset(context.Plugins, *spawn, entity, asset, editor, context.Session.GetAssetEditor());
        return entity;
    }

    void MakeAt(EditorContext& context, AssetID asset, const glm::vec3& position)
    {
        const ConstEntity entity = Make(context, asset, context.Session.GetTop());
        if (!entity)
            return;

        entity_commands::PutAt(context.Session, entity, position);
        context.Session.SelectEntity(entity);
    }

    bool CanGive(const EditorContext& context, ConstEntity entity, const TypeInfo& type)
    {
        return entity && !entity.Has<InstancedComponent>() && FindDropField(context.Session.GetTypes(), entity, type) != nullptr;
    }

    void Give(EditorContext& context, AssetID asset, ConstEntity entity)
    {
        const AssetInfo* info = context.Session.GetAssets().Database().GetInfo(asset);
        if (!info || !entity)
            return;

        if (const FieldInfo* target = FindDropField(context.Session.GetTypes(), entity, *info->Type))
            AssignAsset(context.Plugins, *target, entity, asset, context.Session.GetSceneEditor(), context.Session.GetAssetEditor());
    }
}
