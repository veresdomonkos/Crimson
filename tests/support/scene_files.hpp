#pragma once
#include <string>
#include <string_view>
#include <utility>

#include <crimson/assets/asset_manager.hpp>
#include <crimson/scene/scene_asset.hpp>

namespace crimson::tests
{
    // The text of a scene file whose root has these entities under it, "{ ... }, { ... }", and nothing else
    inline std::string SceneWith(std::string_view underRoot)
    {
        return R"({ "version": 3, "root": { "id": "00000000-0000-4000-8000-00000000f00d", "children": [ )" + std::string(underRoot) + " ] } }";
    }

    // The text of a scene file with this root, "{ ... }"
    inline std::string SceneOf(std::string_view root)
    {
        return R"({ "version": 3, "root": )" + std::string(root) + " }";
    }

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
