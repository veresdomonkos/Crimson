#pragma once
#include <string>
#include <vector>

#include "crimson/scene/component_builder.hpp"
#include "crimson/scene/entity.hpp"

namespace crimson
{
    class AssetManager;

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

    // Whether components can be added to the entity here, and entities put under it. An instance and what is inside one are as
    // their scene has them.
    [[nodiscard]] bool CanAddTo(ConstEntity entity);

    // Whether an instance has the component from its scene, which is all but what is among its own keys in the file: the name,
    // transform and active flag. Those are of the scene it is placed in. False for an entity that is no instance.
    [[nodiscard]] bool IsFromItsScene(ConstEntity entity, const TypeInfo& component);

    // Whether the component is the entity's to change and save here: all of an ordinary entity's, none of one inside an
    // instance, and of an instance only what isn't from its scene
    [[nodiscard]] bool IsOwn(ConstEntity entity, const TypeInfo& component);

    // Loads the assets the entity's components refer to
    void LoadComponentAssets(AssetManager& assets, ConstEntity entity);
}
