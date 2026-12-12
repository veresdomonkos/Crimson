#pragma once
#include <array>
#include <optional>
#include <string_view>
#include <vector>

#include "crimson/asset_manager/asset_id.hpp"
#include "crimson/asset_manager/asset_traits.hpp"
#include "crimson/scene/scene.hpp"

namespace crimson
{
    // A scene's id, as scenes contain scene instances
    using SceneID = TypedAssetID<Scene>;

    template <>
    struct AssetTraits<Scene>
    {
        static constexpr std::string_view Name = "Scene"; // as files have it
        static constexpr std::array<std::string_view, 1> Extensions = { ".scene" };

        // A scene is its own document, as a file that is the asset is
        using Document = Scene;
        static constexpr DocumentFile Stored = DocumentFile::Asset;

        static void Fields(FieldBuilder<Scene>& fields);

        // Refuses one saved by a newer version, for a file that can't be read to be left alone rather than saved over
        static std::optional<Scene> Import(Scene document, ImportSource& source);

        static const Scene& DocumentOf(const Scene& scene) { return scene; }
        static Scene& DocumentOf(Scene& scene) { return scene; }
        static std::vector<CompanionFile> Companions(const Scene&, const AssetInfo&, AssetManager&) { return {}; }
    };

    namespace scene_files
    {
        // An id of its own for every entity, with the main camera following its entity
        void GiveNewIds(Scene& scene);

        // A copy of the engine's template scene, for a new scene to start from, with ids of its own. It is read from its
        // file, so the template itself is never loaded. Empty if it can't be read.
        [[nodiscard]] std::optional<Scene> New(const AssetManager& assets);
    }
}
