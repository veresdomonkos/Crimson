#pragma once
#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/component_types.hpp>
#include <crimson/scene/entity.hpp>
#include <crimson/types/type_registry.hpp>

// What the editor does to the components of the open scene's entities, besides setting their fields
namespace crimson::editor
{
    class TypePlugins;

    // Adds the component the preset is of, and sets it up with the preset
    void ApplyPreset(const TypeInfo& type, const ComponentPreset& preset, Entity entity, const AssetDatabase& assets);

    // The first field that makes an entity from a dropped asset of this type, or none
    [[nodiscard]] const FieldInfo* FindSpawnField(const TypeRegistry& registry, const TypeInfo& asset);

    // The first field of the component that a dropped asset of this type is set on, or none
    [[nodiscard]] const FieldInfo* FindDropField(const TypeInfo& component, const TypeInfo& asset);

    // The same in the components the entity has
    [[nodiscard]] const FieldInfo* FindDropField(const TypeRegistry& registry, Entity entity, const TypeInfo& asset);

    // What follows once the editor gave a field of the component a value: loads what it refers to, lets the plugin of its type
    // set what follows from it (FieldAssigned), loads what that refers to, then constrains the component
    void FinishAssign(const TypePlugins& plugins, const FieldInfo& field, MutAnyPtr component, AssetManager& assets);

    // Loads the asset and sets an asset field with it, or the first element of a list, which is added if there is none, then
    // FinishAssign, in one write. Returns whether it was set, which it isn't when the field takes no asset of its type or
    // already holds it.
    bool AssignAsset(const TypePlugins& plugins, const FieldInfo& field, Entity entity, AssetID asset, AssetManager& assets);
}
