#pragma once
#include <span>

#include "crimson/assets/asset_manager.hpp"
#include "crimson/scene/entity.hpp"
#include "crimson/scene/scene.hpp"

namespace crimson
{
    // A scene a game starts with: the root it is copied from, which an open scene has and so has a SceneAsset, with its settings
    struct StartScene
    {
        ConstEntity Root;
        SceneSettings Settings;
        SceneID Asset; // empty for one without a file
    };

    // Makes the scene what a game starts from: an empty root, where the engine's scope is, the first scene under it, and each
    // other one under the one before. The entities keep their ids, and the settings are the last scene's. What the scenes use
    // has to be loaded.
    void OpenGameScene(Scene& game, std::span<const StartScene> scenes, const AssetManager& assets);
}
