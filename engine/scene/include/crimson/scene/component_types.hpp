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

    // Loads the assets the entity's components refer to
    void LoadComponentAssets(AssetManager& assets, ConstEntity entity);
}
