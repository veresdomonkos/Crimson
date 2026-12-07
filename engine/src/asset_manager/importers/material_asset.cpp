#include "crimson/asset_manager/importers/material_asset.hpp"

#include "crimson/asset_manager/asset_database.hpp"

namespace crimson::engine_materials
{
    constexpr std::string_view kDefaultMaterialPath = "engine/materials/M_Default.mat";
    constexpr std::string_view kMissingMaterialPath = "engine/materials/internal/M_Missing.mat";

    MaterialID Default(const AssetDatabase& assets)
    {
        return assets.Find<MaterialAsset>(kDefaultMaterialPath);
    }

    MaterialID Missing(const AssetDatabase& assets)
    {
        return assets.Find<MaterialAsset>(kMissingMaterialPath);
    }
}
