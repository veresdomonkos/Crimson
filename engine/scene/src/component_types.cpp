#include "crimson/scene/component_types.hpp"

#include <optional>

#include "crimson/assets/asset_fields.hpp"
#include "crimson/assets/asset_manager.hpp"
#include "crimson/core/log.hpp"
#include "crimson/types/type_registry.hpp"

namespace crimson
{
    void CopyComponent(const TypeInfo& type, Entity from, Entity to)
    {
        const ComponentFacet& component = *ComponentOf(type);

        if (component.Has(from))
            component.Copy(from.GetRegistry(), from.GetRaw(), to.GetRegistry(), to.GetRaw());
    }

    void ApplyPreset(const TypeInfo& type, const ComponentPreset& preset, Entity entity, const AssetDatabase& assets)
    {
        const ComponentFacet& component = *ComponentOf(type);

        component.Add(entity);
        component.Patch(entity, [&](MutAnyPtr target)
        {
            preset.Apply(target, assets);
            return true;
        });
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
            if (!ComponentOf(type)->Has(entity))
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

    void LoadComponentAssets(AssetManager& assets, Entity entity)
    {
        const DocumentContext context = assets.Context();

        for (const TypeInfo& type : Components(assets.Types()))
        {
            const ConstAnyPtr component = ComponentOf(type)->Find(entity.GetRegistry(), entity.GetRaw());
            if (!component)
                continue;

            for (const FieldInfo& field : type.Fields)
            {
                const AssetFieldFacet* facet = field.Facets.Find<AssetFieldFacet>();

                if (facet && facet->ForEachReference)
                    facet->ForEachReference(component, &context, [&assets](AssetID id) { assets.Load(id); });
            }
        }
    }

    void AssignField(const FieldInfo& field, Entity entity, AssetManager& assets)
    {
        const TypeInfo* type = field.Owner;
        const ComponentFacet* component = type ? ComponentOf(*type) : nullptr;
        if (!component || !component->Has(entity))
            return;

        const size_t index = static_cast<size_t>(&field - type->Fields.data());

        // The hooks look at what the field refers to, and set fields that refer to more
        LoadComponentAssets(assets, entity);

        component->Patch(entity, [&](MutAnyPtr target)
        {
            for (const AssignedHook& hook : component->Assigned)
            {
                if (hook.Field == index)
                    hook.Run(target, assets);
            }

            return true;
        });

        LoadComponentAssets(assets, entity);

        if (component->Constrain)
        {
            component->Patch(entity, [&](MutAnyPtr target)
            {
                component->Constrain(target);
                return true;
            });
        }
    }

    bool AssignAsset(const FieldInfo& field, Entity entity, AssetID asset, AssetManager& assets)
    {
        const TypeInfo* type = field.Owner;
        const ComponentFacet* component = type ? ComponentOf(*type) : nullptr;
        const AssetDrop* drop = DropOf(field);

        if (!component || !drop || !drop->Assign)
            return false;

        assets.Load(asset);

        bool assigned = false;
        const bool has = component->Patch(entity, [&](MutAnyPtr target)
        {
            assigned = drop->Assign(target, asset, assets);
            return assigned;
        });

        if (!has || !assigned)
            return false;

        AssignField(field, entity, assets);
        return true;
    }
}
