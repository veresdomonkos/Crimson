#include "crimson/runtime/game_scene.hpp"

#include "crimson/scene/entity_copy.hpp"
#include "crimson/scene/scene_instances.hpp"

namespace crimson
{
    void OpenGameScene(Scene& game, std::span<const StartScene> scenes, const AssetManager& assets)
    {
        game.Clear();

        Entity under = game.GetRoot();

        for (const StartScene& scene : scenes)
        {
            under = CopyEntity(scene.Root, game.Entities(), under, assets.Types());
            ExpandSceneInstances(under, assets, scene.Asset);
            game.SetSettings(scene.Settings);
        }
    }
}
