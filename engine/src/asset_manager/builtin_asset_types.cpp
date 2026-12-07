#include "crimson/asset_manager/asset_manager.hpp"
#include "crimson/asset_manager/formats/material_format.hpp"
#include "crimson/asset_manager/formats/scene_format.hpp"
#include "crimson/asset_manager/importers/material_importer.hpp"
#include "crimson/asset_manager/importers/mesh_importer.hpp"
#include "crimson/asset_manager/importers/scene_asset.hpp"
#include "crimson/asset_manager/importers/shader_importer.hpp"
#include "crimson/asset_manager/importers/texture_importer.hpp"

namespace crimson
{
    // The one place that names every type of asset the engine has. Each comes after the ones it uses.
    void RegisterBuiltinAssetTypes(AssetManager& assets)
    {
        assets.RegisterType<TextureAsset, TextureImporter>(kTextureFormat);
        assets.RegisterType<ShaderAsset, ShaderImporter>(kShaderFormat);
        assets.RegisterType<MeshAsset, MeshImporter>(kMeshFormat);
        assets.RegisterType<MaterialAsset, MaterialImporter>(MaterialFormat());
        assets.RegisterType<SceneAsset>(SceneFormat(assets.Components()));
    }
}
