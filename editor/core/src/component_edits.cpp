#include "crimson/editor/component_edits.hpp"

#include <crimson/assets/asset_fields.hpp>
#include <crimson/scene/component_builder.hpp>

#include "crimson/editor/inspector/type_plugin.hpp"

namespace crimson::editor
{
    void ApplyPreset(const TypeInfo& type, const ComponentPreset& preset, Entity entity, const AssetDatabase& assets)
    {
        entity.Emplace(type);
        entity.Patch(type, [&](MutAnyPtr target) { preset.Apply(target, assets); });
    }

    // Whether an asset of the type can be dropped on the field
    static bool Takes(const FieldInfo& field, const TypeInfo& asset)
    {
        const AssetRefFacet* reference = DropReferenceOf(*field.Type);
        return reference && reference->Asset == &asset;
    }

    const FieldInfo* FindSpawnField(const TypeRegistry& registry, const TypeInfo& asset)
    {
        for (const TypeInfo& type : Components(registry))
        {
            for (const FieldInfo& field : type.Fields)
            {
                if (ComponentHintsOf(field).SpawnsFrom && Takes(field, asset))
                    return &field;
            }
        }

        return nullptr;
    }

    const FieldInfo* FindDropField(const TypeInfo& component, const TypeInfo& asset)
    {
        for (const FieldInfo& field : component.Fields)
        {
            if (ComponentHintsOf(field).DropTarget && Takes(field, asset))
                return &field;
        }

        return nullptr;
    }

    const FieldInfo* FindDropField(const TypeRegistry& registry, Entity entity, const TypeInfo& asset)
    {
        for (const TypeInfo& type : Components(registry))
        {
            if (!entity.Has(type))
                continue;

            if (const FieldInfo* field = FindDropField(type, asset))
                return field;
        }

        return nullptr;
    }

    void FinishAssign(const TypePlugins& plugins, const FieldInfo& field, MutAnyPtr component, AssetManager& assets)
    {
        const ComponentFacet* facet = ComponentOf(*field.Owner);
        if (!facet || component.Type() != field.Owner)
            return;

        // The plugin looks at what the field refers to, and sets fields that refer to more
        LoadReferences(assets, component);

        if (const TypePlugin* plugin = plugins.For(*field.Owner))
            plugin->FieldAssigned(field, component, assets);

        LoadReferences(assets, component);

        if (facet->Constrain)
            facet->Constrain(component);
    }

    bool AssignAsset(const TypePlugins& plugins, const FieldInfo& field, Entity entity, AssetID asset, AssetManager& assets)
    {
        const TypeInfo& type = *field.Owner;
        const AssetInfo* info = assets.Database().GetInfo(asset);
        const AssetRefFacet* reference = DropReferenceOf(*field.Type);

        // Told before anything is changed, as a refused drop on an empty list would leave an element behind
        if (!ComponentOf(type) || !entity.Has(type) || !info || !reference || info->Type != reference->Asset)
            return false;

        assets.Load(asset);

        return PatchIfChanged(entity, type, [&](MutAnyPtr component)
        {
            MutAnyPtr value = field.In(component);

            if (const ListFacet* list = field.Type->Facets.Find<ListFacet>())
            {
                if (list->Size(value) == 0)
                    list->Resize(value, 1);

                value = list->MutableAt(value, 0);
            }

            reference->Set(value, asset, assets.Database());
            FinishAssign(plugins, field, component, assets);
        });
    }
}
