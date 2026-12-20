#include "crimson/scene/component_types.hpp"

#include <cassert>
#include <optional>

#include "crimson/assets/asset_fields.hpp"
#include "crimson/assets/asset_manager.hpp"
#include "crimson/core/log.hpp"
#include "crimson/types/type_registry.hpp"

namespace crimson
{
    void CopyComponent(const TypeInfo& type, Entity from, Entity to)
    {
        to.GetEntities()->CopyComponent(type, *from.GetEntities(), from.GetRaw(), to.GetRaw());
    }

    void ApplyPreset(const TypeInfo& type, const ComponentPreset& preset, Entity entity, const AssetDatabase& assets)
    {
        entity.Emplace(type);
        entity.Patch(type, [&](MutAnyPtr target) { preset.Apply(target, assets); });
    }

    bool PatchIfChanged(Entity entity, const TypeInfo& component, const std::function<void(MutAnyPtr)>& edit)
    {
        const ConstAnyPtr current = entity.Find(component);
        assert(current && component.Value && "Only a component the entity has, which can be copied and compared, is edited as a copy");

        AnyValue copy = component.Value->Copy(current);
        copy.Patch(edit);

        if (component.Value->Equal(current, copy.View()))
            return false;

        entity.Patch(component, [&](MutAnyPtr target) { component.Value->Assign(target, copy.View()); });
        return true;
    }

    const FieldInfo* FindSpawnField(const TypeRegistry& registry, const TypeInfo& asset)
    {
        for (const TypeInfo& type : Components(registry))
        {
            for (const FieldInfo& field : type.Fields)
            {
                const AssetDrop* drop = DropOf(field);

                if (drop && drop->SpawnsFrom && drop->Type == &asset)
                    return &field;
            }
        }

        return nullptr;
    }

    const FieldInfo* FindDropField(const TypeRegistry& registry, Entity entity, const TypeInfo& asset)
    {
        for (const TypeInfo& type : Components(registry))
        {
            if (!entity.Has(type))
                continue;

            for (const FieldInfo& field : type.Fields)
            {
                const AssetDrop* drop = DropOf(field);

                if (drop && drop->DropTarget && drop->Type == &asset)
                    return &field;
            }
        }

        return nullptr;
    }

    void LoadReferences(AssetManager& assets, ConstAnyPtr component)
    {
        const TypeInfo* type = component.Type();
        if (!component || !type)
            return;

        const DocumentContext context = assets.Context();

        for (const FieldInfo& field : type->Fields)
        {
            const AssetFieldFacet* facet = field.Facets.Find<AssetFieldFacet>();

            if (facet && facet->ForEachReference)
                facet->ForEachReference(component, &context, [&assets](AssetID id) { assets.Load(id); });
        }
    }

    void LoadComponentAssets(AssetManager& assets, Entity entity)
    {
        for (const TypeInfo& type : Components(assets.Types()))
            LoadReferences(assets, entity.Find(type));
    }

    void AssignField(const FieldInfo& field, MutAnyPtr component, AssetManager& assets)
    {
        const TypeInfo* type = field.Owner;
        const ComponentFacet* facet = type ? ComponentOf(*type) : nullptr;
        if (!facet || component.Type() != type)
            return;

        const size_t index = static_cast<size_t>(&field - type->Fields.data());

        // The hooks look at what the field refers to, and set fields that refer to more
        LoadReferences(assets, component);

        for (const AssignedHook& hook : facet->Assigned)
        {
            if (hook.Field == index)
                hook.Run(component, assets);
        }

        LoadReferences(assets, component);

        if (facet->Constrain)
            facet->Constrain(component);
    }

    void AssignField(const FieldInfo& field, Entity entity, AssetManager& assets)
    {
        const TypeInfo* type = field.Owner;
        if (!type || !ComponentOf(*type) || !entity.Has(*type))
            return;

        PatchIfChanged(entity, *type, [&](MutAnyPtr component) { AssignField(field, component, assets); });
    }

    bool AssignAsset(const FieldInfo& field, Entity entity, AssetID asset, AssetManager& assets)
    {
        const TypeInfo* type = field.Owner;
        const AssetDrop* drop = DropOf(field);

        if (!type || !ComponentOf(*type) || !entity.Has(*type) || !drop || !drop->Assign)
            return false;

        assets.Load(asset);

        // A drop that is refused, or sets what the field already holds, changes the copy not at all, so nothing is written
        bool assigned = false;

        const bool written = PatchIfChanged(entity, *type, [&](MutAnyPtr component)
        {
            if (drop->Assign(component, asset, assets))
            {
                assigned = true;
                AssignField(field, component, assets);
            }
        });

        return assigned && written;
    }
}
