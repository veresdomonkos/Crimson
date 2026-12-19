#pragma once
#include <optional>

#include "crimson/assets/asset_id.hpp"
#include "crimson/assets/mesh.hpp"
#include "crimson/assets/texture.hpp"
#include "crimson/types/any_ptr.hpp"
#include "crimson/scene/scene.hpp"

namespace crimson
{
    class AssetManager;
    class ImportOutputs;
    class ImportSource;
    class TypeRegistry;

    // A scene's id, as scenes contain scene instances
    using SceneID = TypedAssetID<Scene>;

    // Reads a .gltf or .glb into a scene of its node tree, with an entity for each node and a mesh renderer on the ones that
    // have a mesh, which can't be edited as it is made again from the file. Its meshes, materials and the textures it holds
    // are sub-assets, which a scene instance of it uses like any other.
    struct GltfImporter
    {
        // What is used for an output of the model in place of the one its import makes, by the name of the output: one that
        // was extracted, or picked from other files
        SubAssetRemap<Mesh> Meshes;
        SubAssetRemap<Material> Materials;
        SubAssetRemap<Texture> Textures;

        bool Import(ImportSource& source, ImportOutputs& outputs) const;

        bool operator==(const GltfImporter&) const = default;
    };

    template <>
    struct TypeDescription<GltfImporter>
    {
        static constexpr std::string_view kId = "GltfImporter";
        static constexpr std::string_view kName = "glTF Importer";

        static void Describe(TypeBuilder<GltfImporter>& type);
    };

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
