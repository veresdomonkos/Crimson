#pragma once
#include <crimson/assets/asset_database.hpp>
#include <crimson/scene/entity.hpp>
#include <glm/vec3.hpp>

#include "crimson/editor/editor_context.hpp"

// What an asset that is dropped on the scene does, which the Scene view and the Hierarchy both take: it makes an entity,
// or it is given to one that is there.
namespace crimson::editor::asset_drop
{
    // Whether dropping an asset of the type does anything
    [[nodiscard]] bool Takes(const EditorContext& context, const TypeInfo& type);

    // Whether it makes an entity, such as a mesh or a scene, rather than being given to one
    [[nodiscard]] bool MakesEntity(const EditorContext& context, const TypeInfo& type);

    // False for a scene that the open one would then contain
    [[nodiscard]] bool CanMake(const EditorContext& context, const AssetInfo& asset);

    // The entity of an asset that makes one, under the parent, as the Create menu makes them. Invalid where it can't.
    ConstEntity Make(EditorContext& context, AssetID asset, ConstEntity parent);

    // Make under the top, at the position in the world, and selected
    void MakeAt(EditorContext& context, AssetID asset, const glm::vec3& position);

    // The entity has a field that takes an asset of the type
    [[nodiscard]] bool CanGive(const EditorContext& context, ConstEntity entity, const TypeInfo& type);
    void Give(EditorContext& context, AssetID asset, ConstEntity entity);
}
