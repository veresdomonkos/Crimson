#include "crimson/editor/component_edits.hpp"

#include <crimson/assets/asset_fields.hpp>
#include <crimson/scene/component_builder.hpp>
#include <crimson/scene/component_types.hpp>

#include "crimson/editor/asset_editor.hpp"
#include "crimson/editor/inspector/type_plugin.hpp"
#include "crimson/editor/scene_editor.hpp"

namespace crimson::editor
{
    // Whether an asset of the type can be dropped on the field
    static bool Takes(const FieldInfo& field, const TypeInfo& asset)
    {
        return DroppedAssetOf(*field.Type) == &asset;
    }

    const FieldInfo* FindSpawnField(const TypeRegistry& registry, const TypeInfo& asset)
    {
        for (const TypeInfo& type : Components(registry))
        {
            for (const FieldInfo& field : type.Fields)
            {
                if (field.Hints.SpawnsFrom && Takes(field, asset))
                    return &field;
            }
        }

        return nullptr;
    }

    const FieldInfo* FindDropField(const TypeInfo& component, const TypeInfo& asset)
    {
        for (const FieldInfo& field : component.Fields)
        {
            if (field.Hints.DropTarget && Takes(field, asset))
                return &field;
        }

        return nullptr;
    }

    const FieldInfo* FindDropField(const TypeRegistry& registry, ConstEntity entity, const TypeInfo& asset)
    {
        for (const TypeInfo& type : Components(registry))
        {
            if (!entity.Has(type) || !IsOwn(entity, type))
                continue;

            if (const FieldInfo* field = FindDropField(type, asset))
                return field;
        }

        return nullptr;
    }

    void FinishAssign(const TypePlugins& plugins, const FieldInfo& field, MutAnyPtr component, AssetEditor& assetEditor)
    {
        const ComponentInfo* info = ComponentOf(*field.Owner);
        if (!info || component.Type() != field.Owner)
            return;

        // The plugin looks at what the field refers to. What it sets is loaded with the edit.
        assetEditor.LoadReferences(component);

        if (const TypePlugin* plugin = plugins.For(*field.Owner))
            plugin->FieldAssigned(field, component, assetEditor.GetAssets());

        if (info->Constrain)
            info->Constrain(component);
    }

    bool AssignAsset(const TypePlugins& plugins, const FieldInfo& field, ConstEntity entity, AssetID asset, SceneEditor& sceneEditor, AssetEditor& assetEditor)
    {
        const TypeInfo& type = *field.Owner;
        const AssetDatabase& database = assetEditor.GetAssets().Database();
        const AssetInfo* info = database.GetInfo(asset);

        // Told before anything is changed, as a refused drop on an empty list would leave an element behind
        if (!ComponentOf(type) || !info || !Takes(field, *info->Type))
            return false;

        return sceneEditor.Edit(entity, type, [&](MutAnyPtr component)
        {
            MutAnyPtr value = field.In(component);

            if (field.Type->Kind == ValueKind::List)
            {
                const ListAccess& list = field.Type->List;
                if (list.Size(value) == 0)
                    list.Resize(value, 1);

                value = list.MutableAt(value, 0);
            }

            SetAsset(value, asset, database);
            FinishAssign(plugins, field, component, assetEditor);
        }, "Assign " + field.Hints.Label);
    }
}
