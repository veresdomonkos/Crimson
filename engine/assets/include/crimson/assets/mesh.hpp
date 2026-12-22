#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "crimson/assets/asset_id.hpp"
#include "crimson/assets/material.hpp"
#include "crimson/assets/asset_fields.hpp"
#include "crimson/renderer/mesh.hpp"
#include "crimson/types/any_ptr.hpp"

namespace crimson
{
    class ImportOutputs;
    class ImportSource;

    // A model's geometry, as it is read from its file, whole and not yet on the GPU
    struct Mesh
    {
        std::vector<MeshVertex> Vertices;
        std::vector<uint32_t> Indices;
        std::vector<SubMesh> SubMeshes;
        std::vector<std::string> MaterialSlots; // one name per material slot, which SubMesh::MaterialSlot and a renderer's MaterialAssets index
        MeshBounds Bounds;
    };

    using MeshID = TypedAssetID<Mesh>;

    // Reads an .obj into a mesh, and the materials its .mtl files name into sub-assets named after them. Reads the .mtl
    // files through the source too, so changing one imports the model again.
    struct ObjImporter
    {
        bool FlipV = true;

        // What is used for a material of the model in place of the one its import makes, by the name of the material: one
        // that was extracted, or picked from other files
        std::map<std::string, MaterialID> Materials;

        bool Import(ImportSource& source, ImportOutputs& outputs) const;

        bool operator==(const ObjImporter&) const = default;
    };

    template <>
    struct TypeDescription<Mesh>
    {
        static constexpr std::string_view kId = "Mesh";
        static constexpr std::string_view kName = "Mesh";

        static void Describe(TypeBuilder<Mesh>& type);
    };

    template <>
    struct TypeDescription<ObjImporter>
    {
        static constexpr std::string_view kId = "ObjImporter";
        static constexpr std::string_view kName = "OBJ Importer";

        static void Describe(TypeBuilder<ObjImporter>& type);
    };
}
