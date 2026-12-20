#pragma once
#include <functional>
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

    // Edits a copy of the entity's component, which it has to have, and writes it back only if the edit changed it, as one
    // Patch. This is the rule for every edit that is made on a copy, like a widget's: a frame that changes nothing writes
    // nothing. Returns whether it wrote.
    bool PatchIfChanged(Entity entity, const TypeInfo& component, const std::function<void(MutAnyPtr)>& edit);

    // Loads the assets the component refers to, for what is shown of it to be there
    void LoadReferences(AssetManager& assets, ConstAnyPtr component);

    // Loads the assets the entity's components refer to
    void LoadComponentAssets(AssetManager& assets, Entity entity);

    // After a field of a component was given a value, the way the editor does it, on the component itself: loads what it
    // refers to, runs the hooks of the field, which can set other fields too, loads what those refer to, then constrains it.
    void AssignField(const FieldInfo& field, MutAnyPtr component, AssetManager& assets);

    // The same on the entity's component, written once if it changed something
    void AssignField(const FieldInfo& field, Entity entity, AssetManager& assets);

    // Loads the asset and sets an asset field with it, or the first entry of a list, then AssignField, in one write. A list
    // with entries is sized to them first, and one without any has nowhere to put it. Returns whether it was set, which it
    // isn't when the drop is refused or the field already holds the asset.
    bool AssignAsset(const FieldInfo& field, Entity entity, AssetID asset, AssetManager& assets);
}
