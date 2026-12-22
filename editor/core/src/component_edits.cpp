#include "crimson/editor/component_edits.hpp"

#include <cstddef>

#include <crimson/assets/asset_fields.hpp>
#include <crimson/scene/component_builder.hpp>

namespace crimson::editor
{
    void ApplyPreset(const TypeInfo& type, const ComponentPreset& preset, Entity entity, const AssetDatabase& assets)
    {
        entity.Emplace(type);
        entity.Patch(type, [&](MutAnyPtr target) { preset.Apply(target, assets); });
    }

    // The type of asset a field holds, in a list too, or null if it holds none
    static const TypeInfo* AssetTypeOf(const FieldInfo& field)
    {
        const AssetRefFacet* reference = LeafOf(*field.Type).Facets.Find<AssetRefFacet>();
        return reference ? reference->Asset : nullptr;
    }

    const FieldInfo* FindSpawnField(const TypeRegistry& registry, const TypeInfo& asset)
    {
        for (const TypeInfo& type : Components(registry))
        {
            for (const FieldInfo& field : type.Fields)
            {
                if (ComponentHintsOf(field).SpawnsFrom && AssetTypeOf(field) == &asset)
                    return &field;
            }
        }

        return nullptr;
    }

    const FieldInfo* FindDropField(const TypeInfo& component, const TypeInfo& asset)
    {
        for (const FieldInfo& field : component.Fields)
        {
            if (ComponentHintsOf(field).DropTarget && AssetTypeOf(field) == &asset)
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

    void FinishAssign(const FieldInfo& field, MutAnyPtr component, AssetManager& assets)
    {
        const ComponentFacet* facet = ComponentOf(*field.Owner);
        if (!facet || component.Type() != field.Owner)
            return;

        // The hook looks at what the field refers to, and sets fields that refer to more
        LoadReferences(assets, component);

        if (const auto& assigned = ComponentHintsOf(field).WhenAssigned)
            assigned(component, assets);

        LoadReferences(assets, component);

        if (facet->Constrain)
            facet->Constrain(component);
    }

    // Sets the field's value to the asset, or a list's first element. The elements a list has entries for are made, as the
    // first may be the only one chosen.
    static bool Drop(const FieldInfo& field, MutAnyPtr component, AssetID asset, const AssetManager& assets)
    {
        MutAnyPtr value = field.In(component);

        if (const ListFacet* list = field.Type->Facets.Find<ListFacet>())
        {
            const auto& entries = ComponentHintsOf(field).Entries;
            const size_t count = entries ? entries(component, assets).size() : list->Size(value);
            if (count == 0)
                return false;

            if (list->Size(value) < count)
                list->Resize(value, count);

            value = list->MutableAt(value, 0);
        }

        const AssetRefFacet* reference = value.Type()->Facets.Find<AssetRefFacet>();
        return reference && reference->Set(value, asset, assets.Database());
    }

    bool AssignAsset(const FieldInfo& field, Entity entity, AssetID asset, AssetManager& assets)
    {
        const TypeInfo& type = *field.Owner;
        if (!ComponentOf(type) || !entity.Has(type) || !AssetTypeOf(field))
            return false;

        assets.Load(asset);

        // A drop that is refused, or sets what the field already holds, changes the copy not at all, so nothing is written
        bool assigned = false;

        const bool written = PatchIfChanged(entity, type, [&](MutAnyPtr component)
        {
            if (Drop(field, component, asset, assets))
            {
                assigned = true;
                FinishAssign(field, component, assets);
            }
        });

        return assigned && written;
    }
}
