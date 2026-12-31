#pragma once
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "crimson/assets/asset_database.hpp"
#include "crimson/scene/scene_asset.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/reflection/any_value.hpp"
#include "crimson/reflection/type_info.hpp"
#include "crimson/reflection/type_registry.hpp"

namespace crimson
{
    // Entities that are made again from other entities, with ids of their own. What is under an entity comes with it, and a
    // reference between the entities that are copied points at the copies. A reference to another entity stays if the scene
    // has that entity, and is cleared if it doesn't. Everything that is made is in the scene's own entities, which a copy of
    // an instance root is expanded in again.
    namespace scene_fragments
    {
        // Copies each entity, which is put right after the original, under the same parent, with its local values as they
        // are. An entity that is under another one in the list is only copied with it. The copies are the ones that were made,
        // in the order of the list, or none for a scene that would contain itself, and for the root, which nothing goes next to.
        // The owner is the scene, if it has a file.
        std::vector<Entity> Duplicate(Scene& scene, std::span<const ConstEntity> entities, AssetManager& assets, SceneID owner);

        // The entities as text, for the clipboard, with each one that isn't under another of them in the world space it is
        // in now, as its parent may not be there when it is pasted
        [[nodiscard]] std::string Write(std::span<const ConstEntity> entities, const AssetManager& assets);

        // Makes the entities of the text under the parent, from the index among its children on, and keeps them where they were
        // in the world. Returns the ones that are made, none for text that isn't
        // entities, which the clipboard may well hold and which isn't an error. A broken fragment, and one that would make the
        // scene contain itself, are logged, and make nothing.
        std::vector<Entity> Paste(std::string_view text, Scene& scene, ConstEntity parent, size_t index, AssetManager& assets, SceneID owner);
    }

    // The values of one component, as text, for the clipboard. They go through the registered type's fields, so any
    // component has them, including the ones that are registered at runtime.
    namespace component_values
    {
        // Empty if the entity doesn't have the component
        [[nodiscard]] std::string Write(const TypeInfo& type, ConstEntity entity, const AssetDatabase& assets);

        // The registered component the text holds the values of, or null for text that isn't any, which the clipboard may hold
        [[nodiscard]] const TypeInfo* TypeOfText(std::string_view text, const TypeRegistry& types);

        // The component with those values, for an entity of the scene. An entity in it that the scene doesn't have is cleared.
        // Empty for text that isn't the values of a registered component.
        [[nodiscard]] AnyValue Read(std::string_view text, const Scene& scene, const AssetManager& assets);
    }
}
