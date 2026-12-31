#pragma once
#include <crimson/scene/entity.hpp>
#include <crimson/reflection/type_registry.hpp>

// What the editor does to the components of the open scene's entities, besides setting their fields
namespace crimson::editor
{
    class AssetEditor;
    class SceneEditor;
    class TypePlugins;

    // The first field that makes an entity from a dropped asset of this type, or none
    [[nodiscard]] const FieldInfo* FindSpawnField(const TypeRegistry& registry, const TypeInfo& asset);

    // The first field of the component that a dropped asset of this type is set on, or none
    [[nodiscard]] const FieldInfo* FindDropField(const TypeInfo& component, const TypeInfo& asset);

    // The same in the components the entity has that can be changed here (IsOwn)
    [[nodiscard]] const FieldInfo* FindDropField(const TypeRegistry& registry, ConstEntity entity, const TypeInfo& asset);

    // What follows once the editor gave a field of the component a value, on the copy that is edited: loads what it refers to,
    // lets the plugin of its type set what follows from it (FieldAssigned), then constrains the component
    void FinishAssign(const TypePlugins& plugins, const FieldInfo& field, MutAnyPtr component, AssetEditor& assetEditor);

    // Sets an asset field of the entity's component with the asset, or the first element of a list, which is added if there is
    // none, then FinishAssign, in one edit. Returns whether it was set, which it isn't when the field takes no asset of its
    // type or already holds it.
    bool AssignAsset(const TypePlugins& plugins, const FieldInfo& field, ConstEntity entity, AssetID asset, SceneEditor& sceneEditor, AssetEditor& assetEditor);
}
