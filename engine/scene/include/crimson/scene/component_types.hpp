#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "crimson/assets/asset_id.hpp"
#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/entity.hpp"

namespace crimson
{
    class AssetDatabase;
    class AssetManager;
    class TypeRegistry;
    struct FieldInfo;
    struct TypeInfo;

    // A component an entity had in its file that isn't registered, kept as it was to be saved again with it
    struct UnknownComponent
    {
        std::string TypeId;
        std::string Json;

        bool operator==(const UnknownComponent&) const = default;
    };

    struct UnknownComponents
    {
        std::vector<UnknownComponent> Components;
    };

    // Copies the component, if the entity has it, onto the other, replacing the one it has
    void CopyComponent(const TypeInfo& type, Entity from, Entity to);

    // Adds the component the preset is of, and sets it up with the preset
    void ApplyPreset(const TypeInfo& type, const ComponentPreset& preset, Entity entity, const AssetDatabase& assets);

    // The first field that makes an entity from a dropped asset of this type, or none
    [[nodiscard]] const FieldInfo* FindSpawnField(const TypeRegistry& registry, const TypeInfo& asset);

    // The first field of a component the entity has that a dropped asset of this type is set on, or none
    [[nodiscard]] const FieldInfo* FindDropField(const TypeRegistry& registry, Entity entity, const TypeInfo& asset);

    // Loads the assets the entity's components refer to, for what is shown of them to be there
    void LoadComponentAssets(AssetManager& assets, Entity entity);

    // After a field of the entity's component was given a value, the way the editor does it: loads what it refers to, runs
    // the hooks of the field, which can set other fields too, loads what those refer to, then constrains the component.
    void AssignField(const FieldInfo& field, Entity entity, AssetManager& assets);

    // Loads the asset and sets an asset field with it, or the first entry of a list, then AssignField. A list with entries
    // is sized to them first, and one without any has nowhere to put it. Returns whether it was set.
    bool AssignAsset(const FieldInfo& field, Entity entity, AssetID asset, AssetManager& assets);
}
