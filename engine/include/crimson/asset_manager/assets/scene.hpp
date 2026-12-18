#pragma once
#include <optional>

#include "crimson/asset_manager/asset_id.hpp"
#include "crimson/scene/scene.hpp"

namespace crimson
{
    class AssetManager;
    class TypeRegistry;

    // A scene's id, as scenes contain scene instances
    using SceneID = TypedAssetID<Scene>;

    namespace scene_files
    {
        // An id of its own for every entity, with every reference to one (the main camera, and what the components hold)
        // following its entity
        void GiveNewIds(Scene& scene, const TypeRegistry& types);

        // A copy of the engine's template scene, for a new scene to start from, with ids of its own. It is read from its
        // file, so the template itself is never loaded. Empty if it can't be read.
        [[nodiscard]] std::optional<Scene> New(const AssetManager& assets);
    }
}
