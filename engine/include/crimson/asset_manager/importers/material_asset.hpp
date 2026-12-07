#pragma once
#include <array>
#include <string_view>

#include "crimson/asset_manager/asset_id.hpp"
#include "crimson/asset_manager/importers/shader_asset.hpp"
#include "crimson/asset_manager/importers/texture_asset.hpp"
#include "crimson/asset_manager/material_data.hpp"
#include "crimson/renderer/resource_handles.hpp"

namespace crimson
{
    // A .mat file, loaded as a material. Its file says what it is made from.
    struct MaterialAsset
    {
        using Loaded = MaterialHandle;
        using Data = MaterialData;

        static constexpr std::string_view Name = "Material"; // as files have it
        static constexpr std::array<AssetType, 2> Uses = { AssetType::Of<ShaderAsset>(), AssetType::Of<TextureAsset>() }; // the types it is made from, unloaded after it
    };

    using MaterialID = TypedAssetID<MaterialAsset>;

    class AssetDatabase;

    // The engine's own materials, which every project has
    namespace engine_materials
    {
        // What an empty material slot draws
        [[nodiscard]] MaterialID Default(const AssetDatabase& assets);

        // What a missing material, or one that fails to load, draws: an unlit magenta one, to be seen
        [[nodiscard]] MaterialID Missing(const AssetDatabase& assets);
    }
}
