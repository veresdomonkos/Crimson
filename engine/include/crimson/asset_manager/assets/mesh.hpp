#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "crimson/asset_manager/asset_id.hpp"
#include "crimson/asset_manager/asset_traits.hpp"
#include "crimson/renderer/mesh.hpp"

namespace crimson
{
    // What a model is imported with
    struct MeshSettings
    {
        bool FlipV = true;

        bool operator==(const MeshSettings&) const = default;
    };

    // A model's geometry, as it is read from its file, whole and not yet on the GPU
    struct Mesh
    {
        std::vector<MeshVertex> Vertices;
        std::vector<uint32_t> Indices;
        std::vector<SubMesh> SubMeshes;
        std::vector<std::string> MaterialSlots; // one name per material slot, which SubMesh::MaterialSlot and a renderer's MaterialAssets index
        MeshBounds Bounds;
        MeshSettings Settings; // what it was imported with
    };

    using MeshID = TypedAssetID<Mesh>;

    template <>
    struct AssetTraits<Mesh>
    {
        static constexpr std::string_view Name = "Mesh"; // as files have it
        static constexpr std::array<std::string_view, 1> Extensions = { ".obj" };

        using Document = MeshSettings;
        static constexpr DocumentFile Stored = DocumentFile::Meta;

        static void Fields(FieldBuilder<MeshSettings>& fields);

        // Reads the .mtl files the model names through the source too, so changing one imports the model again
        static std::optional<Mesh> Import(MeshSettings document, ImportSource& source);

        static const MeshSettings& DocumentOf(const Mesh& mesh) { return mesh.Settings; }
        static MeshSettings& DocumentOf(Mesh& mesh) { return mesh.Settings; }

        // A material for each one the .obj's .mtl files name, in materials/ next to it. Temporary (see AssetTraits).
        static std::vector<CompanionFile> Companions(const Mesh& mesh, const AssetInfo& info, AssetManager& assets);
    };
}
