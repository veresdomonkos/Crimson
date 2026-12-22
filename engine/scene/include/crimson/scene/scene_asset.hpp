#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <string>

#include "crimson/assets/asset_id.hpp"
#include "crimson/assets/mesh.hpp"
#include "crimson/assets/texture.hpp"
#include "crimson/types/any_ptr.hpp"
#include "crimson/scene/scene.hpp"
#include "crimson/scene/scene_entities.hpp"

namespace crimson
{
    class AssetManager;
    class ImportOutputs;
    class ImportSource;
    class TypeRegistry;

    namespace scene_files
    {
        // The newest file version this reads
        inline constexpr int32_t kVersion = 1;
    }

    // What a .scene file says, and the asset a scene is: its settings and the entities it has itself, with their hierarchy
    // and components, and not what its instances bring. A Scene is opened from it and written back to it (Scene::Open and
    // WriteTo), so while one is open only saving changes the asset. It can't be copied, and entities point to it, so it
    // stays where it is while any is in use. It has no observer and no copy or compare of its own.
    struct SceneAsset
    {
        SceneSettings Settings;
        int32_t Version = scene_files::kVersion; // of the file it was read from
        SceneEntities Entities;
    };

    // Reads a .gltf or .glb into a scene of its node tree, with an entity for each node and a mesh renderer on the ones that
    // have a mesh, which can't be edited as it is made again from the file. Its meshes, materials and the textures it holds
    // are sub-assets, which a scene instance of it uses like any other.
    struct GltfImporter
    {
        // What is used for an output of the model in place of the one its import makes, by the name of the output: one that
        // was extracted, or picked from other files
        std::map<std::string, MeshID> Meshes;
        std::map<std::string, MaterialID> Materials;
        std::map<std::string, TextureID> Textures;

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

    template <>
    struct TypeDescription<SceneAsset>
    {
        static constexpr std::string_view kId = "Scene";
        static constexpr std::string_view kName = "Scene";

        static void Describe(TypeBuilder<SceneAsset>& type);
    };

    namespace scene_files
    {
        // An id of its own for every entity, with every reference to one (the main camera, and what the components hold)
        // following its entity
        void GiveNewIds(SceneAsset& scene, const TypeRegistry& types);

        // A copy of the engine's template scene, for a new scene to start from, with ids of its own. It is read from its
        // file, so the template itself is never loaded. Empty if it can't be read.
        [[nodiscard]] std::optional<SceneAsset> New(const AssetManager& assets);
    }
}
