#pragma once
#include <string>
#include <vector>

#include <crimson/scene/entity.hpp>
#include <crimson/scene/scene.hpp>
#include <crimson/scene/scene_asset.hpp>
#include <crimson/reflection/type_registry.hpp>

namespace crimson::editor
{
    // A reference from inside what a scene was made of to something outside it, which its file can't have
    struct OutsideReference
    {
        EntityID Entity;       // that has it, in the open scene
        std::string Component; // its name, and the label of the field
        std::string Field;
        EntityID Named;
    };

    struct EntityScene
    {
        SceneAsset Content;
        std::vector<OutsideReference> LeftOut; // which are empty in the content
    };

    // The content of a scene made of the entity and what is under it, which keep their ids. The entity is its root, at
    // position zero and without a name, so it is called what the file is.
    EntityScene SceneOfEntity(const Scene& scene, ConstEntity entity, const TypeRegistry& types);
}
