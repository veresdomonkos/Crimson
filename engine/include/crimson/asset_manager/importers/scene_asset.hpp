#pragma once
#include <array>
#include <string_view>

#include "crimson/asset_manager/asset_id.hpp"
#include "crimson/asset_manager/scene_data.hpp"

namespace crimson
{
    // A .scene file. It loads as nothing: it is read as data through its format (SceneFormat) instead.
    struct SceneAsset
    {
        using Data = SceneData;

        static constexpr std::string_view Name = "Scene"; // as files have it
        static constexpr std::array<AssetType, 0> Uses{}; // a scene loads nothing, so it holds nothing
    };

    using SceneID = TypedAssetID<SceneAsset>;
}
