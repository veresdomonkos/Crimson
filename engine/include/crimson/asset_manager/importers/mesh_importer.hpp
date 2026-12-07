#pragma once
#include "crimson/asset_manager/asset_importer.hpp"
#include "crimson/asset_manager/formats/file_format.hpp"
#include "crimson/asset_manager/importers/mesh_asset.hpp"

namespace crimson
{
    // .obj files, which start with their V flipped
    extern const FileFormat kMeshFormat;

    class MeshImporter final : public AssetImporter<MeshAsset>
    {
    public:
        std::optional<Mesh> Load(const AssetSource&, ImportContext&) override;
        void Unload(Mesh&, GpuResourceManager&) override;

        // A material for each one the .obj's .mtl files name, in materials/ next to it
        [[nodiscard]] std::vector<CompanionFile> Companions(const AssetSource&, AssetLoader&) const override;
    };
}
