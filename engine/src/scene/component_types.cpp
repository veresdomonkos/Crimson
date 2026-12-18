#include "crimson/scene/component_types.hpp"

#include <optional>

#include "crimson/asset_manager/asset_manager.hpp"
#include "crimson/core/log.hpp"
#include "crimson/types/type_registry.hpp"

namespace crimson
{
    void CopyComponent(const TypeRegistration& type, Entity from, Entity to)
    {
        if (type.Component->Has(from))
            type.Component->Copy(from.GetRegistry(), from.GetHandle(), to.GetRegistry(), to.GetHandle());
    }

    void ApplyPreset(const TypeRegistration& type, const ComponentPreset& preset, Entity entity, const AssetDatabase& assets)
    {
        type.Component->Add(entity);
        preset.Apply(type.Component->Get(entity), assets);
    }

    FieldRef FindSpawnField(const TypeRegistry& registry, AssetType asset)
    {
        for (const TypeRegistration& type : registry.Components())
        {
            for (size_t index = 0; index < type.Fields.size(); ++index)
            {
                const std::optional<AssetDrop>& drop = type.Fields[index].Drop;

                if (drop && drop->SpawnsFrom && drop->Type == asset)
                    return { &type, index };
            }
        }

        return {};
    }

    FieldRef FindDropField(const TypeRegistry& registry, Entity entity, AssetType asset)
    {
        for (const TypeRegistration& type : registry.Components())
        {
            if (!type.Component->Has(entity))
                continue;

            for (size_t index = 0; index < type.Fields.size(); ++index)
            {
                const std::optional<AssetDrop>& drop = type.Fields[index].Drop;

                if (drop && drop->DropTarget && drop->Type == asset)
                    return { &type, index };
            }
        }

        return {};
    }

    void LoadComponentAssets(AssetManager& assets, Entity entity)
    {
        for (const TypeRegistration& type : assets.Types().Components())
        {
            const void* component = type.Component->Has(entity) ? type.Component->Get(entity) : nullptr;
            if (!component)
                continue;

            for (const FieldInfo& field : type.Fields)
                field.ForEachReference(component, assets.Context(), [&assets](AssetID id) { assets.Load(id); });
        }
    }

    void AssignField(const TypeRegistration& type, size_t field, Entity entity, AssetManager& assets)
    {
        void* component = type.Component->Get(entity);
        if (!component)
            return;

        // The hooks look at what the field refers to, and set fields that refer to more
        LoadComponentAssets(assets, entity);

        for (const AssignedHook& hook : type.Component->Assigned)
        {
            if (hook.Field == field)
                hook.Run(component, assets);
        }

        LoadComponentAssets(assets, entity);

        if (type.Component->Constrain)
            type.Component->Constrain(component);
    }

    bool AssignAsset(const TypeRegistration& type, size_t field, Entity entity, AssetID asset, AssetManager& assets)
    {
        void* component = type.Component->Get(entity);
        const std::optional<AssetDrop>& drop = type.Fields[field].Drop;

        if (!component || !drop)
            return false;

        assets.Load(asset);

        if (!drop->Assign(component, asset, assets))
            return false;

        AssignField(type, field, entity, assets);
        return true;
    }
}
