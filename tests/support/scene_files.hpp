#pragma once
#include <string>
#include <utility>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/scene_asset.hpp>

namespace crimson::tests
{
    // What saving the open scene writes: the text of its scene asset after it is made what the scene is
    inline std::string WrittenScene(const AssetManager& assets, const Scene& scene)
    {
        SceneAsset asset;
        scene.WriteTo(asset, assets.Types());
        return assets.WriteAsset<SceneAsset>(asset);
    }

    // Saves the open scene to the file of its asset, as the editor does
    inline bool SaveScene(AssetManager& assets, SceneID id, const Scene& scene)
    {
        SceneAsset asset;
        scene.WriteTo(asset, assets.Types());
        return assets.Save(id, std::move(asset));
    }
}
